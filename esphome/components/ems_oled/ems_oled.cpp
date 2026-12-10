/*
 * ems_oled.cpp - Vedi ems_oled.h. Fasi dell'animazione di accensione come boot_stages.c:
 *   E (misure): OK alla prima lettura del misuratore RETE, FAIL dopo 10 s
 *   M (WiFi)  : OK quando la scheda è connessa, FAIL dopo 30 s
 *   S (HA)    : OK quando Home Assistant si collega all'API, FAIL se il WiFi è fallito o dopo
 *               20 s dalla connessione (Home Assistant può metterci qualche secondo più di MQTT)
 */

#include "ems_oled.h"
#include <cmath>
#include <cstring>
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "esphome/components/wifi/wifi_component.h"
#ifdef USE_API
#include "esphome/components/api/api_server.h"
#endif

namespace esphome {
namespace ems_oled {

static const char *const TAG = "ems_oled";

static const uint32_t TIMEOUT_MEASURE_MS = 10000;
static const uint32_t TIMEOUT_WIFI_MS = 30000;
static const uint32_t TIMEOUT_HA_MS = 20000;
static const uint32_t FLUSH_BUDGET_MS = 12;   // I2C per ogni giro di loop()
static const int MERGE_GAP = 6;               // colonne uguali sotto cui si uniscono due tratti
static const uint32_t RETRY_MS = 5000;

void EmsOled::setup() {
  memset(fb_, 0, sizeof(fb_));
  memset(shadow_, 0, sizeof(shadow_));
  memset(&data_, 0, sizeof(data_));
  boot_anim_set_service_label("HA");
  boot_anim_init(&anim_);
  ui_pages_init(&ui_);
  t0_ms_ = millis();
  present_ = init_panel_();
  if (!present_) {
    ESP_LOGW(TAG, "OLED non risponde a 0x%02X, riprovo tra 5 s", address_);
    retry_ms_ = millis();
  }
}

void EmsOled::dump_config() {
  ESP_LOGCONFIG(TAG, "OLED EMS (SSD1306 128x64)");
  LOG_I2C_DEVICE(this);
}

bool EmsOled::command_(const uint8_t *cmd, size_t len) {
  return this->write_register(0x00, cmd, len) == i2c::ERROR_OK;
}

bool EmsOled::init_panel_() {
  static const uint8_t init_seq[] = {
      0xAE,        // display off
      0x20, 0x02,  // page addressing mode
      0xC8,        // COM scan dec
      0xA1,        // segment remap
      0x40,        // start line 0
      0x81, 0x7F,  // contrasto
      0xA6,        // non invertito
      0xA8, 0x3F,  // multiplex 1/64
      0xD3, 0x00,  // offset
      0xD5, 0x80,  // clock
      0xD9, 0xF1,  // precharge
      0xDA, 0x12,  // COM pins
      0xDB, 0x40,  // VCOMH
      0x8D, 0x14,  // charge pump on
      0xA4,        // segue la RAM
      0xAF         // display on
  };
  if (!command_(init_seq, sizeof(init_seq))) return false;
  full_redraw_ = true;   // lo schermo ha contenuto casuale: al primo invio si manda tutto
  fpage_ = fx_ = 0;
  inverted_ = false;
  panel_on_ = true;
  return true;
}

bool EmsOled::write_run_(int page, int x0, int x1, const uint8_t *row) {
  const uint8_t pos[] = {(uint8_t) (0xB0 | page), (uint8_t) (0x00 | (x0 & 0x0F)), (uint8_t) (0x10 | (x0 >> 4))};
  if (!command_(pos, sizeof(pos))) return false;
  return this->write_register(0x40, row + x0, x1 - x0 + 1) == i2c::ERROR_OK;
}

// Manda una parte del fotogramma (le colonne cambiate): 1 tutto inviato, 0 da continuare, -1 errore I2C
int EmsOled::flush_step_() {
  uint32_t t0 = millis();
  while (fpage_ < 8) {
    const uint8_t *row = fb_ + fpage_ * UI_W;
    uint8_t *old = shadow_ + fpage_ * UI_W;
    if (full_redraw_) {
      if (!write_run_(fpage_, 0, UI_W - 1, row)) return -1;
      memcpy(old, row, UI_W);
      fpage_++;
    } else {
      while (fx_ < UI_W) {
        if (row[fx_] == old[fx_]) {
          fx_++;
          continue;
        }
        int start = fx_, end = fx_, same = 0;
        for (fx_++; fx_ < UI_W; fx_++) {
          if (row[fx_] != old[fx_]) {
            end = fx_;
            same = 0;
          } else if (++same >= MERGE_GAP) {
            break;
          }
        }
        if (!write_run_(fpage_, start, end, row)) return -1;
        memcpy(old + start, row + start, end - start + 1);
        if (millis() - t0 >= FLUSH_BUDGET_MS) return 0;
      }
      fpage_++;
      fx_ = 0;
    }
    if (millis() - t0 >= FLUSH_BUDGET_MS) return 0;
  }
  fpage_ = fx_ = 0;
  full_redraw_ = false;
  return 1;
}

void EmsOled::update_stages_() {
  uint32_t now = millis() - t0_ms_;
  bool wifi = wifi::global_wifi_component != nullptr && wifi::global_wifi_component->is_connected();
  if (stage_[BOOT_STAGE_MEASURE] == BOOT_STAGE_PENDING) {
    if (ems_ != nullptr && ems_->grid_.ever)
      stage_[BOOT_STAGE_MEASURE] = BOOT_STAGE_OK;
    else if (now > TIMEOUT_MEASURE_MS)
      stage_[BOOT_STAGE_MEASURE] = BOOT_STAGE_FAIL;
  }
  if (stage_[BOOT_STAGE_WIFI] == BOOT_STAGE_PENDING) {
    if (wifi) {
      stage_[BOOT_STAGE_WIFI] = BOOT_STAGE_OK;
      wifi_ok_ms_ = (int32_t) now;
    } else if (now > TIMEOUT_WIFI_MS) {
      stage_[BOOT_STAGE_WIFI] = BOOT_STAGE_FAIL;
    }
  }
  if (stage_[BOOT_STAGE_MQTT] == BOOT_STAGE_PENDING) {
    bool ha = false;
#ifdef USE_API
    ha = api::global_api_server != nullptr && api::global_api_server->is_connected();
#endif
    if (stage_[BOOT_STAGE_WIFI] == BOOT_STAGE_FAIL)
      stage_[BOOT_STAGE_MQTT] = BOOT_STAGE_FAIL;
    else if (ha)
      stage_[BOOT_STAGE_MQTT] = BOOT_STAGE_OK;
    else if (wifi_ok_ms_ >= 0 && now - (uint32_t) wifi_ok_ms_ > TIMEOUT_HA_MS)
      stage_[BOOT_STAGE_MQTT] = BOOT_STAGE_FAIL;
  }
}

void EmsOled::collect_(ui_data_t *d) {
  const ems::EmsComponent *e = ems_;
  d->measure_ok = e->measure_ok_;
  d->sim = false;
  d->grid_w = e->measure_ok_ ? e->grid_w_ : NAN;
  d->house_w = e->measure_ok_ ? e->house_w_ : NAN;
  d->pv_w = e->pv_.ok ? e->pv_w_ : NAN;

  uint32_t now = millis();
  for (int i = 0; i < UI_LOADS; i++) {
    const ems::LoadCfg &c = e->cfg_[i];
    const ems::LoadRt &r = e->rt_[i];
    ui_load_t *l = &d->load[i];
    snprintf(l->name, UI_NAME_LEN, "%s", c.name.c_str());
    l->enabled = c.enabled;
    l->on = r.on;
    l->probing = r.probing;
    l->idle = r.idle;
    l->learned = c.learned;
    l->idle_remaining_s = r.idle ? (int) ((int32_t) (r.idle_until_ms - now) / 1000) : 0;
    l->power_w = c.power_w;
    l->priority = c.priority;
    l->mode = c.mode;
    l->since_s = r.ever_switched ? (int) ((now - r.changed_ms) / 1000) : -1;
    l->last_delta_w = r.last_delta;
    l->learn = (int) r.learn;
    l->wait_on_s = e->wait_on_s_(i);
  }

  d->on_timer_s = e->on_timer_;
  d->off_timer_s = e->off_timer_;
  d->next_candidate = e->next_candidate_;
  d->shedding = e->shedding_;
  d->swapping = e->swap_pending_ >= 0;
  d->on_delay_s = e->param_(ems::P_ON_DELAY_S);
  d->off_delay_s = e->param_(ems::P_OFF_DELAY_S);
  d->min_on_s = e->param_(ems::P_MIN_ON_S);
  d->margin_w = e->param_(ems::P_MARGIN_W);
  d->off_import_w = e->param_(ems::P_OFF_IMPORT_W);
  d->shed_w = e->param_(ems::P_SHED_W);

  wifi::WiFiComponent *w = wifi::global_wifi_component;
  d->wifi_ok = w != nullptr && w->is_connected();
  d->ip[0] = d->ssid[0] = '\0';
  d->rssi = 0;
  if (d->wifi_ok) {
    for (auto &ip : w->get_ip_addresses()) {
      if (ip.is_set() && ip.is_ip4()) {
        char buf[network::IP_ADDRESS_BUFFER_SIZE];
        strncpy(d->ip, ip.str_to(buf), sizeof(d->ip) - 1);   // IPv4: al massimo 15 caratteri
        d->ip[sizeof(d->ip) - 1] = '\0';
        break;
      }
    }
    char ssid[wifi::SSID_BUFFER_SIZE];
    snprintf(d->ssid, sizeof(d->ssid), "%s", w->wifi_ssid_to(ssid));
    d->rssi = w->wifi_rssi();
  }

  // Configurazione WiFi: la rete di emergenza della scheda è accesa e non c'è connessione
  d->setup = (w != nullptr && w->is_ap_active() && !d->wifi_ok) ? 1 : 0;
  snprintf(d->ap_ssid, sizeof(d->ap_ssid), "%s", ap_ssid_.c_str());
  snprintf(d->ap_pass, sizeof(d->ap_pass), "%s", ap_pass_.c_str());
  snprintf(d->ap_ip, sizeof(d->ap_ip), "192.168.4.1");
  d->ap_clients = 0;
  d->setup_error[0] = '\0';

  d->svc = "HA";
  d->mqtt_configured = true;
#ifdef USE_API
  d->mqtt_ok = api::global_api_server != nullptr && api::global_api_server->is_connected();
#else
  d->mqtt_configured = false;
#endif
  d->uptime_s = now / 1000;
  d->power_count = 0;   // storico dei blackout: non c'è nella versione ESPHome
}

void EmsOled::loop() {
  uint32_t now = millis();
  if (!present_) {
    if (now - retry_ms_ < RETRY_MS) return;
    retry_ms_ = now;
    present_ = init_panel_();
    if (!present_) return;
  }

  if (pending_) {
    if (now - retry_ms_ < RETRY_MS && retry_ms_ != 0) return;   // dopo un errore I2C
    retry_ms_ = 0;
    int r = flush_step_();
    if (r < 0) {
      ESP_LOGW(TAG, "display non risponde, riprovo tra 5 s");
      full_redraw_ = true;
      fpage_ = fx_ = 0;
      retry_ms_ = millis();
      return;
    }
    if (r == 0) return;
    pending_ = false;
    if (invert_ != inverted_) {
      const uint8_t cmd = invert_ ? 0xA7 : 0xA6;
      if (command_(&cmd, 1)) inverted_ = invert_;
    }
  }

  uint32_t period = booting_ ? BOOT_ANIM_FRAME_MS : UI_FRAME_MS;
  if (now - last_frame_ms_ < period) return;
  last_frame_ms_ = (now - last_frame_ms_ > 3 * period) ? now : last_frame_ms_ + period;

  if (booting_) {
    update_stages_();
    if (boot_anim_step(&anim_, stage_, fb_, &invert_)) {
      pending_ = true;
      return;
    }
    // animazione finita: schermo pulito, poi le pagine
    booting_ = false;
    invert_ = false;
    memset(fb_, 0, sizeof(fb_));
    pending_ = true;
    ESP_LOGI(TAG, "Avvio: misure %s, WiFi %s, HA %s", stage_[0] == BOOT_STAGE_OK ? "OK" : "NO",
             stage_[1] == BOOT_STAGE_OK ? "OK" : "NO", stage_[2] == BOOT_STAGE_OK ? "OK" : "NO");
    return;
  }

  collect_(&data_);
  ui_pages_step(&ui_, &data_, fb_);   // anche da spento: le viste restano aggiornate
  bool want = on_ || data_.setup != 0;
  if (want != panel_on_) {
    const uint8_t cmd = want ? 0xAF : 0xAE;
    if (command_(&cmd, 1)) panel_on_ = want;
    if (want) full_redraw_ = true;   // al ritorno ridisegna tutto
  }
  if (panel_on_) pending_ = true;
}

}  // namespace ems_oled
}  // namespace esphome
