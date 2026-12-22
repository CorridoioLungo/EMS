/*
 * ems.cpp - Misuratori su Modbus RTU e controllo delle prese (porting di firmware/main/meter.c
 * e firmware/main/controller.c). Vedi docs/it/ESPHOME.md e docs/it/CONTROLLO.md.
 *
 * Ogni secondo, sulle prese usate:
 *  - misura assente da più di 10 s       -> spegne le prese in automatico
 *  - prelievo > shed_w per 2 s           -> stacca subito la presa a priorità più bassa
 *  - surplus sufficiente per on_delay_s  -> accende la presa a priorità più alta che ci sta;
 *                                           presa mai misurata: provata con surplus >= probe_min_w;
 *                                           se ci sta solo spegnendo prese meno importanti le spegne,
 *                                           aspetta SWAP_SETTLE_S e accende quella più importante
 *  - prelievo > off_import_w per off_delay_s -> spegne la presa a priorità più bassa
 *  - tempi minimi di acceso/spento
 * Batteria (facoltativa, SOC e potenza da Home Assistant, potenza > 0 = in carica):
 *  - la scarica conta come prelievo: le prese non scaricano mai la batteria;
 *  - la carica conta come surplus solo con SOC >= battery_soc_on (isteresi battery_soc_hyst):
 *    sotto soglia le prese prendono solo quello che la batteria lascia andare in rete.
 */

#include "ems.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome {
namespace ems {

static const char *const TAG = "ems";

// Registri (funzione 0x04, float32 big-endian)
static const uint16_t REG_BLOCK_START = 0x0000;   // 0x0000 V, 0x0006 A, 0x000C W (uguali sui due modelli)
static const uint16_t REG_BLOCK_COUNT = 14;
static const uint16_t SDM_REG_FREQUENCY = 0x0046;
static const uint16_t SDM_REG_IMPORT = 0x0048;    // 0x0048 importata, 0x004A esportata
static const uint16_t DAC_REG_FREQUENCY = 0x0030;
static const uint16_t DAC_REG_IMPORT = 0x0500;    // 0x0500 importata, 0x0502 esportata

static const uint32_t POLL_PERIOD_MS = 1000;
static const uint32_t ENERGY_EVERY_N = 10;
static const uint32_t RESPONSE_TIMEOUT_MS = 500;
static const uint32_t FRAME_GAP_MS = 20;          // > 3,5 caratteri a 2400 baud

static const int MEASURE_TIMEOUT_S = 10;
static const int SHED_CONFIRM_S = 2;
static const int LEARN_SETTLE_S = 30;
static const float IDLE_RATIO = 0.3f;
static const float IDLE_MIN_W = 50.0f;
static const float LEARN_WEIGHT = 0.3f;
static const int SWAP_SETTLE_S = 10;
static const float VOLTAGE_JUMP_V = 3.0f;
static const int BASELINE_MIN = 5;

static float regs_to_float(const uint8_t *p) {
  uint32_t u = ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | p[3];
  float f;
  memcpy(&f, &u, sizeof(f));
  return f;
}

static bool plausible_frequency(float f) { return f > 40.0f && f < 70.0f; }

static float median(const float *v, int n) {
  float tmp[LEARN_SAMPLES > BASELINE_SAMPLES ? LEARN_SAMPLES : BASELINE_SAMPLES];
  memcpy(tmp, v, n * sizeof(float));
  for (int i = 1; i < n; i++) {
    float x = tmp[i];
    int j = i - 1;
    while (j >= 0 && tmp[j] > x) {
      tmp[j + 1] = tmp[j];
      j--;
    }
    tmp[j + 1] = x;
  }
  return (n % 2) ? tmp[n / 2] : 0.5f * (tmp[n / 2 - 1] + tmp[n / 2]);
}

// ---------------------------------------------------------------------------
// Avvio
// ---------------------------------------------------------------------------

void EmsComponent::setup() {
  for (int i = 0; i < LOAD_COUNT; i++) {
    rt_[i].pref = global_preferences->make_preference<LearnedPower>(fnv1_hash("ems_load_power_" + to_string(i)));
    if (!rt_[i].pref.load(&rt_[i].stored)) rt_[i].stored = {0, 0};
    rt_[i].on = loads_[i].relay != nullptr && loads_[i].relay->state;
  }
  read_config_();
  tick_ms_ = millis();
  cycle_ms_ = millis() - POLL_PERIOD_MS;
  log_event_(tr("Controllo prese avviato", "Outlet control started"));
}

void EmsComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "EMS: misuratore rete ID %u, FV ID %u, batteria %s", grid_.address, pv_.address,
                inputs_[I_BATTERY_SOC] != nullptr ? "da Home Assistant" : "assente");
}

const char *EmsComponent::model_name(bool grid) const {
  Model m = grid ? grid_.model : pv_.model;
  return m == Model::SDM120 ? "SDM120M" : m == Model::DAC1100 ? "DAC1100" : "";
}

int EmsComponent::param_(int i) const {
  static const int defaults[P_COUNT] = {200, 60, 100, 30, 300, 300, 2900, 1800, 200, 95, 5};
  if (params_[i] == nullptr || std::isnan(params_[i]->state)) return defaults[i];
  return (int) lroundf(params_[i]->state);
}

// ---------------------------------------------------------------------------
// Modbus RTU: una richiesta alla volta, un ciclo al secondo
// ---------------------------------------------------------------------------

void EmsComponent::loop() {
  uint32_t now = millis();
  if (now - tick_ms_ >= 1000) {
    tick_ms_ = (now - tick_ms_ > 3000) ? now : tick_ms_ + 1000;
    control_tick_();
  }

  if (!busy_) {
    if (now - cycle_ms_ < POLL_PERIOD_MS) return;
    start_cycle_();
  }
  if (!sent_) {
    if (now - sent_ms_ < FRAME_GAP_MS) return;   // silenzio tra due trame
    Req &r = queue_[pos_];
    if (r.kind == ReqKind::FREQUENCY && !grid_.ok) r.meter = &pv_;   // frequenza dal misuratore che risponde
    if (r.kind != ReqKind::BASIC && !r.meter->ok) {   // misuratore che non risponde: salto il resto
      if (++pos_ >= queue_.size()) finish_cycle_();
      return;
    }
    send_(r);
    return;
  }

  uint8_t b;
  while (available() && read_byte(&b)) rx_.push_back(b);
  const Req r = queue_[pos_];   // copia: le risposte possono aggiungere richieste alla coda
  bool done = false, ok = false;
  if (rx_.size() >= 5 && rx_[0] == r.meter->address && rx_[1] == 0x84) {   // eccezione
    done = true;
  } else if (rx_.size() >= 3 && rx_[0] == r.meter->address && rx_[1] == 0x04 && rx_.size() >= 5u + rx_[2]) {
    size_t len = 5u + rx_[2];
    uint16_t crc = crc16(rx_.data(), len - 2);
    ok = rx_[len - 2] == (crc & 0xFF) && rx_[len - 1] == (crc >> 8) && rx_[2] == r.count * 2;
    done = true;
  } else if (now - sent_ms_ > RESPONSE_TIMEOUT_MS) {
    done = true;
  }
  if (!done) return;

  if (ok) {
    handle_response_(r, rx_.data() + 3, rx_[2]);
  } else {
    handle_failure_(r);
  }
  sent_ = false;
  sent_ms_ = now;   // da qui parte il silenzio prima della prossima trama
  if (++pos_ >= queue_.size()) finish_cycle_();
}

void EmsComponent::start_cycle_() {
  cycle_ms_ = millis();
  queue_.clear();
  pos_ = 0;
  queue_.push_back({&grid_, ReqKind::BASIC, REG_BLOCK_START, REG_BLOCK_COUNT});
  queue_.push_back({&pv_, ReqKind::BASIC, REG_BLOCK_START, REG_BLOCK_COUNT});
  if (cycle_n_ % ENERGY_EVERY_N == 0) {
    queue_.push_back({&grid_, ReqKind::ENERGY, 0, 4});
    queue_.push_back({&pv_, ReqKind::ENERGY, 0, 4});
    queue_.push_back({&grid_, ReqKind::FREQUENCY, 0, 2});
  }
  cycle_n_++;
  busy_ = true;
  sent_ = false;
}

void EmsComponent::send_(Req req) {
  Req &r = queue_[pos_];
  r = req;
  bool dac = r.meter->model == Model::DAC1100;
  if (r.kind == ReqKind::ENERGY) r.reg = dac ? DAC_REG_IMPORT : SDM_REG_IMPORT;
  if (r.kind == ReqKind::FREQUENCY) r.reg = dac ? DAC_REG_FREQUENCY : SDM_REG_FREQUENCY;

  uint8_t f[8] = {r.meter->address, 0x04, (uint8_t) (r.reg >> 8), (uint8_t) r.reg, (uint8_t) (r.count >> 8),
                  (uint8_t) r.count, 0, 0};
  uint16_t crc = crc16(f, 6);
  f[6] = crc & 0xFF;
  f[7] = crc >> 8;
  uint8_t b;
  while (available() && read_byte(&b)) {
  }
  rx_.clear();
  write_array(f, sizeof(f));
  sent_ = true;
  sent_ms_ = millis();
}

void EmsComponent::handle_response_(Req r, const uint8_t *d, int len) {
  Meter *m = r.meter;
  switch (r.kind) {
    case ReqKind::BASIC:
      m->voltage = regs_to_float(d + 0x00 * 2);
      m->current = regs_to_float(d + 0x06 * 2);
      m->power = regs_to_float(d + 0x0C * 2);
      if (!m->ok) ESP_LOGI(TAG, "Misuratore ID %u: OK", m->address);
      m->ok = true;
      m->ever = true;
      m->updated_ms = millis();
      if (m->model == Model::UNKNOWN) queue_.insert(queue_.begin() + pos_ + 1, {m, ReqKind::DETECT_SDM, SDM_REG_FREQUENCY, 2});
      break;
    case ReqKind::DETECT_SDM:
    case ReqKind::DETECT_DAC: {
      // Il modello si riconosce da dove sta una frequenza plausibile: l'SDM120M non ha 0x0030,
      // il DAC1100 ha 0 in 0x0046.
      float f = regs_to_float(d);
      if (plausible_frequency(f)) {
        m->model = r.kind == ReqKind::DETECT_SDM ? Model::SDM120 : Model::DAC1100;
        frequency_ = f;
        ESP_LOGI(TAG, "Misuratore ID %u: %s", m->address, model_name(m == &grid_));
        if (texts_[m == &grid_ ? T_GRID_MODEL : T_PV_MODEL] != nullptr)
          texts_[m == &grid_ ? T_GRID_MODEL : T_PV_MODEL]->publish_state(model_name(m == &grid_));
      } else if (r.kind == ReqKind::DETECT_SDM) {
        queue_.insert(queue_.begin() + pos_ + 1, {m, ReqKind::DETECT_DAC, DAC_REG_FREQUENCY, 2});
      }
      break;
    }
    case ReqKind::ENERGY:
      m->import_kwh = regs_to_float(d);
      m->export_kwh = regs_to_float(d + 4);
      break;
    case ReqKind::FREQUENCY:
      frequency_ = regs_to_float(d);
      break;
  }
}

void EmsComponent::handle_failure_(Req r) {
  Meter *m = r.meter;
  if (r.kind == ReqKind::BASIC) {
    errors_++;
    if (m->ok) ESP_LOGW(TAG, "Misuratore ID %u: non risponde", m->address);
    m->ok = false;
    m->model = Model::UNKNOWN;   // si riconosce di nuovo quando torna
  } else if (r.kind == ReqKind::DETECT_SDM) {
    queue_.insert(queue_.begin() + pos_ + 1, {m, ReqKind::DETECT_DAC, DAC_REG_FREQUENCY, 2});
  }
}

void EmsComponent::finish_cycle_() { busy_ = false; }

// ---------------------------------------------------------------------------
// Controllo prese
// ---------------------------------------------------------------------------

void EmsComponent::log_event_(const char *fmt, ...) {
  char msg[96];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);
  ESP_LOGI(TAG, "%s", msg);
  for (int i = LOG_LEN - 1; i > 0; i--) log_[i] = log_[i - 1];
  log_[0] = msg;
  if (log_count_ < LOG_LEN) log_count_++;
  if (texts_[T_EVENT] != nullptr) texts_[T_EVENT]->publish_state(msg);
}

void EmsComponent::read_config_() {
  for (int i = 0; i < LOAD_COUNT; i++) {
    const LoadEntities &e = loads_[i];
    LoadCfg &c = cfg_[i];
    char def[16];
    snprintf(def, sizeof(def), tr("Presa %d", "Outlet %d"), i + 1);
    c.name = (e.name != nullptr && !e.name->state.empty()) ? e.name->state : std::string(def);
    c.enabled = e.used != nullptr && e.used->state && e.relay != nullptr;
    c.priority = (e.priority != nullptr && !std::isnan(e.priority->state)) ? (int) e.priority->state : i + 1;
    c.mode = MODE_AUTO;
    if (e.mode != nullptr) {
      auto idx = e.mode->active_index();
      if (idx.has_value() && *idx <= MODE_ON) c.mode = (int) *idx;
    }
    c.learned = rt_[i].stored.learned != 0;
    c.power_w = rt_[i].stored.power_w;
  }
}

void EmsComponent::store_power_(int i, bool learned, int power_w) {
  bool changed = (rt_[i].stored.learned != 0) != learned || rt_[i].stored.power_w != power_w;
  rt_[i].stored.learned = learned ? 1 : 0;
  rt_[i].stored.power_w = power_w;
  cfg_[i].learned = learned;
  cfg_[i].power_w = power_w;
  if (changed) rt_[i].pref.save(&rt_[i].stored);
}

void EmsComponent::priority_order_(int order[LOAD_COUNT]) const {
  for (int i = 0; i < LOAD_COUNT; i++) order[i] = i;
  for (int i = 1; i < LOAD_COUNT; i++) {
    int x = order[i], j = i - 1;
    while (j >= 0 && cfg_[order[j]].priority > cfg_[x].priority) {
      order[j + 1] = order[j];
      j--;
    }
    order[j + 1] = x;
  }
}

float EmsComponent::recent_median_(int k) const {
  if (k > history_n_) k = history_n_;
  float v[BASELINE_SAMPLES];
  for (int t = 0; t < k; t++) v[t] = history_[(history_pos_ - 1 - t + BASELINE_SAMPLES) % BASELINE_SAMPLES];
  return median(v, k);
}

bool EmsComponent::set_load_(int i, bool on, const char *reason) {
  if (loads_[i].relay == nullptr) return false;
  if (on)
    loads_[i].relay->turn_on();
  else
    loads_[i].relay->turn_off();
  rt_[i].on = on;
  rt_[i].changed_ms = millis();
  rt_[i].ever_switched = true;
  switch_epoch_++;
  log_event_("%s %s: %s", cfg_[i].name.c_str(), on ? tr("ACCESA", "ON") : tr("spenta", "off"), reason);

  // Riferimento: solo i campioni presi dopo l'ultima commutazione di qualsiasi presa
  int k = samples_since_switch_ < history_n_ ? samples_since_switch_ : history_n_;
  samples_since_switch_ = 0;
  rt_[i].learn = Learn::IDLE;
  if (!on) rt_[i].probing = false;
  if (on && k < BASELINE_MIN) {
    rt_[i].probing = false;
    log_event_(tr("%s: non misurata, commutazione troppo vicina", "%s: not measured, another switch too close"),
               cfg_[i].name.c_str());
  }
  if (on && k >= BASELINE_MIN) {
    rt_[i].baseline = recent_median_(k);
    rt_[i].learn = Learn::SETTLE;
    rt_[i].learn_t0_ms = millis();
    rt_[i].epoch_at_start = switch_epoch_;
  }
  return true;
}

int EmsComponent::swap_victims_(const int order[LOAD_COUNT], int i, float need_w, float *freed_w) const {
  int mask = 0;
  float freed = 0;
  for (int k = LOAD_COUNT - 1; k >= 0 && freed < need_w; k--) {
    int v = order[k];
    const LoadCfg &c = cfg_[v];
    if (v == i || !rt_[v].on || c.mode != MODE_AUTO || !c.learned) continue;
    if (c.priority <= cfg_[i].priority) continue;
    if (secs_since_(rt_[v].changed_ms) < param_(P_MIN_ON_S)) continue;
    mask |= 1 << v;
    freed += c.power_w;
  }
  *freed_w = freed;
  return mask;
}

void EmsComponent::finish_learning_(int i, const int order[LOAD_COUNT], float grid_now) {
  LoadRt &b = rt_[i];
  float m = median(b.samples, b.n);
  float delta = m - b.baseline;
  const LoadCfg c = cfg_[i];
  bool was_probe = b.probing;
  b.last_delta = (int) delta;
  b.learn = Learn::IDLE;
  b.probing = false;

  float idle_threshold = c.learned ? IDLE_RATIO * c.power_w : IDLE_MIN_W;
  if (delta < idle_threshold) {
    b.idle = true;
    b.idle_until_ms = millis() + (uint32_t) param_(P_IDLE_RETRY_S) * 1000;
    log_event_(tr("%s non assorbe (%+d W), riprovo tra %d min", "%s not drawing (%+d W), retry in %d min"),
               c.name.c_str(), (int) delta, param_(P_IDLE_RETRY_S) / 60);
    if (c.mode == MODE_AUTO) set_load_(i, false, tr("non assorbe", "not drawing"));
    return;
  }

  int learned = c.learned ? (int) ((1 - LEARN_WEIGHT) * c.power_w + LEARN_WEIGHT * delta) : (int) delta;
  if (!c.learned || fabsf((float) (learned - c.power_w)) > 0.03f * c.power_w) {
    store_power_(i, true, learned);
  } else {
    cfg_[i].power_w = learned;   // piccola variazione: solo in memoria, come il firmware ESP-IDF
  }
  log_event_(tr("%s assorbe %d W (stima %d W)", "%s draws %d W (estimate %d W)"), c.name.c_str(), (int) delta,
             learned);

  // Fine della prova: se ora si preleva, si spengono prima le prese meno importanti, se bastano;
  // altrimenti si spegne quella appena provata.
  if (was_probe && c.mode == MODE_AUTO && grid_now > param_(P_OFF_IMPORT_W)) {
    float freed;
    int mask = swap_victims_(order, i, grid_now, &freed);
    if (freed >= grid_now) {
      char why[48];
      snprintf(why, sizeof(why), tr("scambio per %s", "swap for %s"), c.name.c_str());
      for (int v = 0; v < LOAD_COUNT; v++)
        if (mask & (1 << v)) set_load_(v, false, why);
    } else {
      set_load_(i, false, tr("prova finita, surplus insufficiente", "test done, surplus too low"));
    }
  }
}

void EmsComponent::update_learning_(float ref, bool ref_ok, const int order[LOAD_COUNT], float grid_now) {
  for (int i = 0; i < LOAD_COUNT; i++) {
    LoadRt &b = rt_[i];
    if (b.learn == Learn::IDLE) continue;
    if (!b.on || b.epoch_at_start != switch_epoch_) {
      b.learn = Learn::IDLE;   // un'altra commutazione falserebbe la misura
      b.probing = false;
      log_event_(tr("%s: misura annullata", "%s: measurement cancelled"), cfg_[i].name.c_str());
      continue;
    }
    if (b.learn == Learn::SETTLE && secs_since_(b.learn_t0_ms) >= LEARN_SETTLE_S) {
      b.learn = Learn::MEASURE;
      b.n = 0;
    } else if (b.learn == Learn::MEASURE && ref_ok) {
      b.samples[b.n++] = ref;
      if (b.n >= LEARN_SAMPLES) finish_learning_(i, order, grid_now);
    }
  }
}

int EmsComponent::lowest_priority_on_(const int order[LOAD_COUNT], bool auto_only, int min_on_s) const {
  for (int k = LOAD_COUNT - 1; k >= 0; k--) {
    int i = order[k];
    if (!rt_[i].on) continue;
    if (auto_only && cfg_[i].mode != MODE_AUTO) continue;
    if (min_on_s > 0 && secs_since_(rt_[i].changed_ms) < min_on_s) continue;
    return i;
  }
  return -1;
}

// Spenta da meno di min_off_s: secondi prima che possa riaccendersi (0 = pronta)
int EmsComponent::wait_on_s_(int i) const {
  if (rt_[i].on || !rt_[i].ever_switched) return 0;
  int wait = param_(P_MIN_OFF_S) - secs_since_(rt_[i].changed_ms);
  return wait > 0 ? wait : 0;
}

bool EmsComponent::off_long_enough_(int i) const {
  return !rt_[i].ever_switched || secs_since_(rt_[i].changed_ms) >= param_(P_MIN_OFF_S);
}

void EmsComponent::control_tick_() {
  read_config_();
  int order[LOAD_COUNT];
  priority_order_(order);

  // Richiesta di rimisurare una presa
  int f = forget_request_;
  if (f >= 0 && f < LOAD_COUNT) {
    forget_request_ = -1;
    store_power_(f, false, 0);
    rt_[f].idle = false;
    log_event_(tr("%s: potenza dimenticata, verrà riprovata", "%s: power forgotten, will be tested again"),
               cfg_[f].name.c_str());
  }

  // Misure, con il verso impostato
  int gs = (switches_[W_INVERT_GRID] != nullptr && switches_[W_INVERT_GRID]->state) ? -1 : 1;
  int ps = (switches_[W_INVERT_PV] != nullptr && switches_[W_INVERT_PV]->state) ? -1 : 1;
  measure_ok_ = grid_.ever && secs_since_(grid_.updated_ms) < MEASURE_TIMEOUT_S;
  grid_w_ = grid_.ok ? gs * grid_.power : NAN;
  pv_w_ = pv_.ok ? ps * pv_.power : NAN;

  // Batteria (facoltativa): potenza > 0 in carica, < 0 in scarica
  battery_soc_ = inputs_[I_BATTERY_SOC] != nullptr ? inputs_[I_BATTERY_SOC]->state : NAN;
  battery_w_ = inputs_[I_BATTERY_POWER] != nullptr ? inputs_[I_BATTERY_POWER]->state : NAN;
  bool batt_ok = !std::isnan(battery_soc_) && !std::isnan(battery_w_);
  if (!batt_ok) {
    battery_priority_ = false;
  } else if (battery_soc_ >= param_(P_BATTERY_SOC_ON)) {
    if (!battery_priority_) log_event_(tr("Batteria al %d%%: il surplus va alle prese", "Battery at %d%%: surplus goes to outlets"), (int) battery_soc_);
    battery_priority_ = true;
  } else if (battery_soc_ < param_(P_BATTERY_SOC_ON) - param_(P_BATTERY_SOC_HYST)) {
    if (battery_priority_) log_event_(tr("Batteria al %d%%: prima la batteria", "Battery at %d%%: battery first"), (int) battery_soc_);
    battery_priority_ = false;
  }
  // Prelievo "effettivo" usato dalla logica: la scarica conta come prelievo, la carica come
  // surplus solo con la batteria sopra soglia. charge_kept = carica che resta alla batteria.
  float charge_kept = (batt_ok && battery_w_ > 0 && !battery_priority_) ? battery_w_ : 0;
  float batt_extra = !batt_ok ? 0 : (battery_w_ < 0 || battery_priority_) ? -battery_w_ : 0;

  house_w_ = (grid_.ok && pv_.ok) ? grid_w_ + pv_w_ - (batt_ok ? battery_w_ : 0) : NAN;
  bool ref_ok = measure_ok_ && !std::isnan(house_w_);
  float ref = ref_ok ? house_w_ : grid_w_;   // senza FV si usa la rete (più rumorosa)
  if (measure_ok_ && !std::isnan(ref)) {
    history_[history_pos_] = ref;
    history_pos_ = (history_pos_ + 1) % BASELINE_SAMPLES;
    if (history_n_ < BASELINE_SAMPLES) history_n_++;
    samples_since_switch_++;
  }
  float grid_eff = measure_ok_ && grid_.ok ? grid_w_ + batt_extra : NAN;
  update_learning_(ref, measure_ok_ && !std::isnan(ref), order, std::isnan(grid_eff) ? 0 : grid_eff);
  priority_order_(order);

  for (int i = 0; i < LOAD_COUNT; i++) {
    if (rt_[i].idle && (int32_t) (millis() - rt_[i].idle_until_ms) >= 0) {
      rt_[i].idle = false;
      log_event_(tr("%s: torno a provarla", "%s: testing it again"), cfg_[i].name.c_str());
    }
  }

  // Prese non usate o in modalità manuale
  for (int i = 0; i < LOAD_COUNT; i++) {
    const LoadCfg &c = cfg_[i];
    if ((!c.enabled || c.mode == MODE_OFF) && rt_[i].on) {
      set_load_(i, false, c.enabled ? tr("manuale OFF", "manual OFF") : tr("presa disabilitata", "outlet disabled"));
    } else if (c.enabled && c.mode == MODE_ON && !rt_[i].on && !shedding_ && off_long_enough_(i)) {
      set_load_(i, true, tr("manuale ON", "manual ON"));
    }
  }

  bool learning = false;
  for (int i = 0; i < LOAD_COUNT; i++) learning |= rt_[i].learn != Learn::IDLE;

  const char *state_msg;
  int candidate = -1;
  if (!measure_ok_ || std::isnan(grid_eff)) {
    for (int i = 0; i < LOAD_COUNT; i++)
      if (rt_[i].on && cfg_[i].mode == MODE_AUTO) set_load_(i, false, tr("misura assente", "no measurement"));
    on_timer_ = off_timer_ = shed_timer_ = abort_timer_ = 0;
    swap_pending_ = -1;
    surplus_w_ = NAN;
    state_msg = tr("MISURA ASSENTE", "NO MEASUREMENT");
  } else {
    float grid = grid_eff;
    float surplus = -grid;
    surplus_w_ = surplus;

    // 1) Distacco per non superare il limite del contatore (prelievo reale, senza batteria)
    shed_timer_ = (grid_w_ > param_(P_SHED_W)) ? shed_timer_ + 1 : 0;
    if (shed_timer_ >= SHED_CONFIRM_S) {
      int victim = lowest_priority_on_(order, true, 0);
      if (victim < 0) victim = lowest_priority_on_(order, false, 0);
      if (victim >= 0) {
        char why[40];
        snprintf(why, sizeof(why), tr("distacco, prelievo %d W", "shedding, import %d W"), (int) grid_w_);
        set_load_(victim, false, why);
      }
      shed_timer_ = 0;
      on_timer_ = 0;
      shedding_ = true;
    } else if (grid_w_ < param_(P_SHED_W) - 300) {
      shedding_ = false;
    }

    // 2a) Scambio in corso: spente le meno importanti, ora si accende la più importante
    if (swap_pending_ >= 0) {
      int i = swap_pending_;
      const LoadCfg &c = cfg_[i];
      if (shedding_ || !c.enabled || c.mode != MODE_AUTO || rt_[i].on) {
        swap_pending_ = -1;
      } else if (secs_since_(swap_t0_ms_) >= SWAP_SETTLE_S) {
        swap_pending_ = -1;
        if (surplus >= c.power_w + param_(P_MARGIN_W)) {
          char why[40];
          snprintf(why, sizeof(why), tr("scambio, surplus %d W", "swap, surplus %d W"), (int) surplus);
          set_load_(i, true, why);
        } else {
          log_event_(tr("%s: scambio annullato, surplus %d W", "%s: swap cancelled, surplus %d W"), c.name.c_str(),
                     (int) surplus);
        }
        on_timer_ = off_timer_ = 0;
      }
    }
    bool busy = learning || swap_pending_ >= 0;

    // 2b) Accensione: la presa a priorità più alta che ci sta nel surplus
    int swap_mask = 0;
    if (!shedding_ && !busy) {
      for (int k = 0; k < LOAD_COUNT && candidate < 0; k++) {
        int i = order[k];
        const LoadCfg &c = cfg_[i];
        if (!c.enabled || c.mode != MODE_AUTO || rt_[i].on || rt_[i].idle || !off_long_enough_(i)) continue;
        if (!c.learned) {
          if (surplus >= param_(P_PROBE_MIN_W)) candidate = i;
          continue;
        }
        float need = c.power_w + param_(P_MARGIN_W);
        if (surplus >= need) {
          candidate = i;
          continue;
        }
        float freed;
        int mask = swap_victims_(order, i, need - surplus, &freed);
        if (mask && surplus + freed >= need) {
          candidate = i;
          swap_mask = mask;
        }
      }
    }
    on_timer_ = (candidate >= 0) ? on_timer_ + 1 : 0;
    if (candidate >= 0 && swap_mask && on_timer_ >= param_(P_ON_DELAY_S)) {
      char why[48];
      snprintf(why, sizeof(why), tr("scambio per %s", "swap for %s"), cfg_[candidate].name.c_str());
      for (int v = 0; v < LOAD_COUNT; v++)
        if (swap_mask & (1 << v)) set_load_(v, false, why);
      swap_pending_ = candidate;
      swap_t0_ms_ = millis();
      on_timer_ = off_timer_ = 0;
    } else if (candidate >= 0 && on_timer_ >= param_(P_ON_DELAY_S)) {
      char why[40];
      bool probe = !cfg_[candidate].learned;
      snprintf(why, sizeof(why), probe ? tr("prova, surplus %d W", "test, surplus %d W") : "surplus %d W",
               (int) surplus);
      rt_[candidate].probing = probe;
      set_load_(candidate, true, why);
      on_timer_ = off_timer_ = 0;
    }

    // 2c) Misura interrotta da un prelievo che non dipende dalla presa in misura
    int meas = -1;
    for (int i = 0; i < LOAD_COUNT; i++)
      if (rt_[i].learn != Learn::IDLE && cfg_[i].mode == MODE_AUTO) meas = i;
    float external = NAN;
    if (meas >= 0) {
      if (cfg_[meas].learned)
        external = grid - cfg_[meas].power_w;
      else if (ref_ok)
        external = rt_[meas].baseline - pv_w_ + charge_kept;
    }
    abort_timer_ = (!std::isnan(external) && external > param_(P_OFF_IMPORT_W)) ? abort_timer_ + 1 : 0;
    if (abort_timer_ >= param_(P_OFF_DELAY_S)) {
      char why[48];
      snprintf(why, sizeof(why), tr("misura interrotta, prelievo %d W", "measurement stopped, import %d W"), (int) grid);
      set_load_(meas, false, why);
      abort_timer_ = off_timer_ = 0;
    }

    // 3) Spegnimento quando si preleva: la presa a priorità più bassa
    off_timer_ = (grid > param_(P_OFF_IMPORT_W) && !learning && swap_pending_ < 0) ? off_timer_ + 1 : 0;
    if (off_timer_ >= param_(P_OFF_DELAY_S)) {
      int victim = lowest_priority_on_(order, true, param_(P_MIN_ON_S));
      if (victim >= 0) {
        char why[40];
        snprintf(why, sizeof(why), tr("prelievo %d W", "import %d W"), (int) grid);
        set_load_(victim, false, why);
        off_timer_ = 0;
      }
    }

    learning = false;
    for (int i = 0; i < LOAD_COUNT; i++) learning |= rt_[i].learn != Learn::IDLE;
    state_msg = shedding_             ? tr("DISTACCO", "SHEDDING")
                : learning            ? tr("Misura presa", "Measuring outlet")
                : swap_pending_ >= 0  ? tr("Scambio prese", "Swapping outlets")
                : charge_kept > 0     ? tr("Carica batteria", "Charging battery")
                : grid_w_ < 0         ? tr("Immissione", "Export")
                                      : tr("Prelievo", "Import");
  }
  status_ = state_msg;
  next_candidate_ = swap_pending_ >= 0 ? swap_pending_ : candidate;
  publish_();
}

// ---------------------------------------------------------------------------
// Pubblicazione verso Home Assistant (solo i valori cambiati)
// ---------------------------------------------------------------------------

static void pub(sensor::Sensor *s, float v) {
  if (s == nullptr) return;
  if (std::isnan(v) && std::isnan(s->state)) return;
  if (!std::isnan(v) && s->has_state() && s->state == v) return;
  s->publish_state(v);
}

static void pub(text_sensor::TextSensor *s, const std::string &v) {
  if (s != nullptr && (!s->has_state() || s->state != v)) s->publish_state(v);
}

static void pub(binary_sensor::BinarySensor *s, bool v) {
  if (s != nullptr) s->publish_state(v);   // il binary sensor pubblica già solo i cambi
}

void EmsComponent::publish_() {
  int gs = (switches_[W_INVERT_GRID] != nullptr && switches_[W_INVERT_GRID]->state) ? -1 : 1;
  int ps = (switches_[W_INVERT_PV] != nullptr && switches_[W_INVERT_PV]->state) ? -1 : 1;
  auto r1 = [](float v) { return std::isnan(v) ? v : roundf(v); };
  auto r2 = [](float v, float k) { return std::isnan(v) ? v : roundf(v * k) / k; };

  pub(sensors_[S_GRID_W], r1(grid_w_));
  pub(sensors_[S_PV_W], r1(pv_w_));
  pub(sensors_[S_HOUSE_W], r1(house_w_));
  pub(sensors_[S_SURPLUS_W], r1(surplus_w_));
  // tensione: una volta al minuto, subito solo se compare, sparisce o cambia di almeno 3 V
  float volt = r2(grid_.ok ? grid_.voltage : pv_.ok ? pv_.voltage : NAN, 10);
  if (sensors_[S_VOLTAGE] != nullptr) {
    float last = sensors_[S_VOLTAGE]->state;
    if (std::isnan(volt) != std::isnan(last) || fabsf(volt - last) >= VOLTAGE_JUMP_V ||
        millis() - voltage_pub_ms_ >= 60000) {
      voltage_pub_ms_ = millis();
      pub(sensors_[S_VOLTAGE], volt);
    }
  }
  pub(sensors_[S_GRID_A], r2(grid_.ok ? grid_.current : NAN, 100));
  pub(sensors_[S_PV_A], r2(pv_.ok ? pv_.current : NAN, 100));
  pub(sensors_[S_FREQUENCY], r2(grid_.ok || pv_.ok ? frequency_ : NAN, 100));
  // se il verso è invertito, importata ed esportata si scambiano
  float imp = gs > 0 ? grid_.import_kwh : grid_.export_kwh;
  float exp = gs > 0 ? grid_.export_kwh : grid_.import_kwh;
  pub(sensors_[S_IMPORT_KWH], grid_.ok ? r2(imp, 100) : NAN);
  pub(sensors_[S_EXPORT_KWH], grid_.ok ? r2(exp, 100) : NAN);
  pub(sensors_[S_PV_KWH], pv_.ok ? r2(ps > 0 ? pv_.import_kwh : pv_.export_kwh, 100) : NAN);
  // contatore degli errori: al massimo una volta al minuto (cresce di 1 al secondo se manca un misuratore)
  if (errors_pub_ms_ == 0 || millis() - errors_pub_ms_ >= 60000) {
    errors_pub_ms_ = millis() | 1;
    pub(sensors_[S_MODBUS_ERRORS], (float) errors_);
  }

  pub(texts_[T_STATUS], status_);
  pub(texts_[T_GRID_MODEL], std::string(grid_.ok ? model_name(true) : ""));
  pub(texts_[T_PV_MODEL], std::string(pv_.ok ? model_name(false) : ""));
  pub(binaries_[B_SHEDDING], shedding_);
  pub(binaries_[B_MEASURE_PROBLEM], !measure_ok_);
  pub(binaries_[B_BATTERY_PRIORITY], battery_priority_);

  for (int i = 0; i < LOAD_COUNT; i++) {
    const LoadCfg &c = cfg_[i];
    const LoadRt &b = rt_[i];
    pub(loads_[i].on, b.on);
    pub(loads_[i].power, c.learned ? (float) c.power_w : NAN);
    pub(loads_[i].wait, (float) ((wait_on_s_(i) + 59) / 60));   // minuti per eccesso
    char st[48];
    if (!c.enabled)
      snprintf(st, sizeof(st), "%s", tr("non usata", "unused"));
    else if (b.learn == Learn::SETTLE)
      snprintf(st, sizeof(st), "%s", tr("misura: si assesta", "measuring: settling"));
    else if (b.learn == Learn::MEASURE)
      snprintf(st, sizeof(st), tr("misura %d/%d", "measuring %d/%d"), b.n, LEARN_SAMPLES);
    else if (b.idle)
      snprintf(st, sizeof(st), tr("non assorbe, riprovo tra %d min", "not drawing, retry in %d min"),
               (int) ((b.idle_until_ms - millis()) / 60000) + 1);
    else if (wait_on_s_(i) >= 60)   // minimo spento, in minuti per eccesso: il testo cambia una volta al minuto
      snprintf(st, sizeof(st), tr("spenta, pronta tra %d min", "off, ready in %d min"), (wait_on_s_(i) + 59) / 60);
    else if (wait_on_s_(i) > 0)
      snprintf(st, sizeof(st), "%s", tr("spenta, pronta tra meno di 1 min", "off, ready in under 1 min"));
    else
      snprintf(st, sizeof(st), "%s", b.on ? tr("accesa", "on") : tr("spenta", "off"));
    pub(loads_[i].state, std::string(st));
  }
}

}  // namespace ems
}  // namespace esphome
