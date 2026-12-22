#pragma once

/*
 * ems.h - Componente ESPHome dell'EMS: legge i due misuratori su RS485 (Modbus RTU, SDM120M o
 * DAC1100 V2 riconosciuti da soli) e comanda le 6 prese col surplus fotovoltaico, con priorità,
 * isteresi, misura automatica della potenza e, se c'è, una batteria che si carica per prima.
 * È la stessa logica di firmware/main/controller.c (vedi docs/it/ESPHOME.md).
 */

#include <cmath>
#include <string>
#include <vector>

#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#include "esphome/components/uart/uart.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/select/select.h"
#include "esphome/components/number/number.h"
#include "esphome/components/text/text.h"

namespace esphome {
namespace ems_oled {
class EmsOled;
}
namespace ems {

static const int LOAD_COUNT = 6;
static const int LOG_LEN = 6;

// Sensori pubblicati dal componente (template sensor in YAML)
enum SensorIdx {
  S_GRID_W, S_PV_W, S_HOUSE_W, S_SURPLUS_W, S_VOLTAGE, S_GRID_A, S_PV_A, S_FREQUENCY,
  S_IMPORT_KWH, S_EXPORT_KWH, S_PV_KWH, S_MODBUS_ERRORS, S_COUNT
};
enum TextIdx { T_STATUS, T_EVENT, T_GRID_MODEL, T_PV_MODEL, T_COUNT };
enum BinaryIdx { B_SHEDDING, B_MEASURE_PROBLEM, B_BATTERY_PRIORITY, B_COUNT };
// Parametri (template number in YAML, salvati nella scheda)
enum ParamIdx {
  P_MARGIN_W, P_ON_DELAY_S, P_OFF_IMPORT_W, P_OFF_DELAY_S, P_MIN_ON_S, P_MIN_OFF_S, P_SHED_W,
  P_IDLE_RETRY_S, P_PROBE_MIN_W, P_BATTERY_SOC_ON, P_BATTERY_SOC_HYST, P_COUNT
};
enum InputIdx { I_BATTERY_SOC, I_BATTERY_POWER, I_COUNT };
enum SwitchIdx { W_INVERT_GRID, W_INVERT_PV, W_COUNT };

enum class Model : uint8_t { UNKNOWN = 0, SDM120, DAC1100 };
enum LoadMode { MODE_AUTO = 0, MODE_OFF = 1, MODE_ON = 2 };
enum class Learn : uint8_t { IDLE = 0, SETTLE, MEASURE };

struct LoadEntities {
  switch_::Switch *relay{nullptr};
  select::Select *mode{nullptr};
  switch_::Switch *used{nullptr};
  number::Number *priority{nullptr};
  text::Text *name{nullptr};
  sensor::Sensor *power{nullptr};
  sensor::Sensor *wait{nullptr};
  text_sensor::TextSensor *state{nullptr};
  binary_sensor::BinarySensor *on{nullptr};
};

// Configurazione di una presa letta dalle entità a ogni secondo
struct LoadCfg {
  std::string name;
  bool enabled;
  int priority;
  int mode;
  bool learned;
  int power_w;
};

struct LearnedPower {
  uint8_t learned;
  int32_t power_w;
} __attribute__((packed));

static const int LEARN_SAMPLES = 60;
static const int BASELINE_SAMPLES = 30;

struct LoadRt {
  bool on{false};
  bool ever_switched{false};
  uint32_t changed_ms{0};
  bool idle{false};
  uint32_t idle_until_ms{0};
  bool probing{false};
  Learn learn{Learn::IDLE};
  uint32_t learn_t0_ms{0};
  float baseline{0};
  float samples[LEARN_SAMPLES];
  int n{0};
  uint32_t epoch_at_start{0};
  int last_delta{0};
  LearnedPower stored{0, 0};
  ESPPreferenceObject pref;
};

struct Meter {
  uint8_t address;
  Model model{Model::UNKNOWN};
  bool ok{false};
  float voltage{NAN}, current{NAN}, power{NAN};
  float import_kwh{NAN}, export_kwh{NAN};
  uint32_t updated_ms{0};
  bool ever{false};
};

class EmsComponent : public Component, public uart::UARTDevice {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // configurazione (da __init__.py)
  void set_addresses(uint8_t grid, uint8_t pv) { grid_.address = grid; pv_.address = pv; }
  void set_english(bool en) { en_ = en; }
  void set_sensor(int i, sensor::Sensor *s) { sensors_[i] = s; }
  void set_text(int i, text_sensor::TextSensor *s) { texts_[i] = s; }
  void set_binary(int i, binary_sensor::BinarySensor *s) { binaries_[i] = s; }
  void set_param(int i, number::Number *n) { params_[i] = n; }
  void set_input(int i, sensor::Sensor *s) { inputs_[i] = s; }
  void set_switch(int i, switch_::Switch *s) { switches_[i] = s; }
  void set_load_relay(int i, switch_::Switch *s) { loads_[i].relay = s; }
  void set_load_mode(int i, select::Select *s) { loads_[i].mode = s; }
  void set_load_used(int i, switch_::Switch *s) { loads_[i].used = s; }
  void set_load_priority(int i, number::Number *n) { loads_[i].priority = n; }
  void set_load_name(int i, text::Text *t) { loads_[i].name = t; }
  void set_load_power(int i, sensor::Sensor *s) { loads_[i].power = s; }
  void set_load_wait(int i, sensor::Sensor *s) { loads_[i].wait = s; }
  void set_load_state(int i, text_sensor::TextSensor *s) { loads_[i].state = s; }
  void set_load_on(int i, binary_sensor::BinarySensor *s) { loads_[i].on = s; }

  // comandi (pulsanti in YAML)
  void forget_load(int i) { if (i >= 0 && i < LOAD_COUNT) forget_request_ = i; }

  // per il display (ems_display.h)
  bool english() const { return en_; }
  float grid_w() const { return grid_w_; }
  float pv_w() const { return pv_w_; }
  float house_w() const { return house_w_; }
  float surplus_w() const { return surplus_w_; }
  float battery_soc() const { return battery_soc_; }
  float battery_w() const { return battery_w_; }
  bool measure_ok() const { return measure_ok_; }
  bool shedding() const { return shedding_; }
  const std::string &status() const { return status_; }
  int log_count() const { return log_count_; }
  const std::string &log_msg(int i) const { return log_[i]; }
  const char *model_name(bool grid) const;
  bool load_enabled(int i) const { return cfg_[i].enabled; }
  bool load_on(int i) const { return rt_[i].on; }
  bool load_idle(int i) const { return rt_[i].idle; }
  bool load_probing(int i) const { return rt_[i].probing || rt_[i].learn != Learn::IDLE; }
  int load_power(int i) const { return cfg_[i].power_w; }
  const std::string &load_name(int i) const { return cfg_[i].name; }

 protected:
  friend class ems_oled::EmsOled;   // il display legge lo stato interno come ui_pages.c nel firmware ESP-IDF
  const char *tr(const char *it, const char *en) const { return en_ ? en : it; }

  // --- Modbus RTU (funzione 0x04, non bloccante) ---
  enum class ReqKind : uint8_t { BASIC, DETECT_SDM, DETECT_DAC, ENERGY, FREQUENCY };
  struct Req {
    Meter *meter;
    ReqKind kind;
    uint16_t reg;
    uint16_t count;
  };
  void start_cycle_();
  void send_(Req r);
  void handle_response_(Req r, const uint8_t *data, int len);
  void handle_failure_(Req r);
  void finish_cycle_();
  std::vector<Req> queue_;
  size_t pos_{0};
  bool busy_{false};
  bool sent_{false};
  uint32_t sent_ms_{0};
  uint32_t cycle_ms_{0};
  uint32_t cycle_n_{0};
  std::vector<uint8_t> rx_;
  uint32_t errors_{0};
  uint32_t errors_pub_ms_{0};
  uint32_t voltage_pub_ms_{0};
  Meter grid_{1};
  Meter pv_{2};
  float frequency_{NAN};

  // --- Controllo prese ---
  void control_tick_();
  void read_config_();
  void log_event_(const char *fmt, ...);
  bool set_load_(int i, bool on, const char *reason);
  void priority_order_(int order[LOAD_COUNT]) const;
  int swap_victims_(const int order[LOAD_COUNT], int i, float need_w, float *freed_w) const;
  void finish_learning_(int i, const int order[LOAD_COUNT], float grid_now);
  void update_learning_(float ref, bool ref_ok, const int order[LOAD_COUNT], float grid_now);
  int lowest_priority_on_(const int order[LOAD_COUNT], bool auto_only, int min_on_s) const;
  bool off_long_enough_(int i) const;
  int wait_on_s_(int i) const;
  float recent_median_(int k) const;
  int secs_since_(uint32_t t) const { return (int) ((millis() - t) / 1000); }
  int param_(int i) const;
  void store_power_(int i, bool learned, int power_w);
  void publish_();

  sensor::Sensor *sensors_[S_COUNT]{};
  text_sensor::TextSensor *texts_[T_COUNT]{};
  binary_sensor::BinarySensor *binaries_[B_COUNT]{};
  number::Number *params_[P_COUNT]{};
  sensor::Sensor *inputs_[I_COUNT]{};
  switch_::Switch *switches_[W_COUNT]{};
  LoadEntities loads_[LOAD_COUNT];
  LoadCfg cfg_[LOAD_COUNT];
  LoadRt rt_[LOAD_COUNT];

  bool en_{false};
  uint32_t tick_ms_{0};
  int forget_request_{-1};
  uint32_t switch_epoch_{0};
  float history_[BASELINE_SAMPLES];
  int history_n_{0}, history_pos_{0};
  int samples_since_switch_{0};
  int swap_pending_{-1};
  int next_candidate_{-1};   // prossima presa da accendere (per il display)
  uint32_t swap_t0_ms_{0};
  int on_timer_{0}, off_timer_{0}, shed_timer_{0}, abort_timer_{0};
  bool shedding_{false};
  bool measure_ok_{false};
  bool battery_priority_{false};   // batteria sopra soglia: la sua carica conta come surplus
  float grid_w_{NAN}, pv_w_{NAN}, house_w_{NAN}, surplus_w_{NAN};
  float battery_soc_{NAN}, battery_w_{NAN};
  std::string status_;
  std::string log_[LOG_LEN];
  int log_count_{0};
};

}  // namespace ems
}  // namespace esphome
