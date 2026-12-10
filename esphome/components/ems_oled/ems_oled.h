#pragma once

/*
 * ems_oled.h - Display OLED SSD1306 128x64 della versione ESPHome: animazione di accensione e
 * pagine a rotazione disegnate dallo stesso codice del firmware ESP-IDF (boot_anim.c,
 * ui_pages.c). Al display si mandano solo le colonne cambiate, come ssd1306_fb.c, a piccoli
 * pezzi per non fermare il resto (il bus I2C va a 100 kHz per il PCF8574).
 */

#include <string>

#include "esphome/core/component.h"
#include "esphome/components/i2c/i2c.h"
#include "esphome/components/ems/ems.h"
#include "boot_anim.h"
#include "ui_pages.h"

namespace esphome {
namespace ems_oled {

class EmsOled : public Component, public i2c::I2CDevice {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_ems(ems::EmsComponent *e) { ems_ = e; }
  void set_ap(const std::string &ssid, const std::string &pass) {
    ap_ssid_ = ssid;
    ap_pass_ = pass;
  }
  // Display acceso o spento (interruttore "Display"); durante la configurazione WiFi resta acceso
  void set_on(bool on) { on_ = on; }

 protected:
  bool init_panel_();
  bool command_(const uint8_t *cmd, size_t len);
  bool write_run_(int page, int x0, int x1, const uint8_t *row);
  int flush_step_();
  void update_stages_();
  void collect_(ui_data_t *d);

  ems::EmsComponent *ems_{nullptr};
  std::string ap_ssid_, ap_pass_;
  bool on_{true};
  bool panel_on_{true};
  bool present_{false};
  uint32_t retry_ms_{0};

  uint8_t fb_[UI_FB_SIZE];
  uint8_t shadow_[UI_FB_SIZE];
  bool full_redraw_{true};
  bool pending_{false};   // fotogramma disegnato, non ancora tutto sul display
  int fpage_{0}, fx_{0};  // dove è arrivato l'invio
  uint32_t last_frame_ms_{0};

  bool booting_{true};
  boot_anim_t anim_;
  boot_stage_t stage_[3]{BOOT_STAGE_PENDING, BOOT_STAGE_PENDING, BOOT_STAGE_PENDING};
  uint32_t t0_ms_{0};
  int32_t wifi_ok_ms_{-1};
  bool invert_{false}, inverted_{false};

  ui_pages_t ui_;
  ui_data_t data_;
};

}  // namespace ems_oled
}  // namespace esphome
