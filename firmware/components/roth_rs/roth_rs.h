#pragma once

#include <string>
#include <vector>

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/uart/uart.h"
#include "esphome/core/component.h"

namespace esphome::roth_rs {

// Listen-only decoder for the controller -> module line of the Roth/TECH RS bus.
//
// Frame: 02 26 | address (2) | blocks | 02 18 | CRC-16 (2), all big-endian.
// Block: command (2) | length (2) | data, padded to a multiple of 4.
// The controller's text travels in 0x1788 blocks whose data starts 03 01, split
// over several frames: <LISTWY|1.0.0|flag|id,parent,type,fields...|...>.
class RothRS : public PollingComponent, public uart::UARTDevice {
 public:
  void loop() override;
  void update() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_frames_sensor(sensor::Sensor *sensor) { this->frames_sensor_ = sensor; }
  void set_crc_errors_sensor(sensor::Sensor *sensor) { this->crc_errors_sensor_ = sensor; }
  // field: position in a type-101 object after "id,parent,101,"; value is multiplied by scale.
  void add_zone_sensor(uint16_t zone, uint8_t field, float scale, sensor::Sensor *sensor) {
    this->zone_sensors_.push_back({zone, field, scale, sensor});
  }
  void add_zone_binary_sensor(uint16_t zone, uint8_t field, binary_sensor::BinarySensor *sensor) {
    this->zone_binary_sensors_.push_back({zone, field, sensor});
  }

 protected:
  struct ZoneSensor {
    uint16_t zone;
    uint8_t field;
    float scale;
    sensor::Sensor *sensor;
  };
  struct ZoneBinarySensor {
    uint16_t zone;
    uint8_t field;
    binary_sensor::BinarySensor *sensor;
  };

  void handle_byte_(uint8_t byte);
  bool try_frame_();
  void handle_text_(const uint8_t *data, size_t len);
  void handle_message_(const std::string &message);
  void handle_object_(const std::string &object);

  // Largest frame seen is ~170 bytes; give up on anything much longer.
  static constexpr size_t MAX_FRAME = 320;
  static constexpr size_t MAX_MESSAGE = 4096;

  std::vector<uint8_t> frame_;
  std::string message_;
  bool in_message_{false};

  uint32_t bytes_{0};
  uint32_t frames_{0};
  uint32_t crc_errors_{0};
  sensor::Sensor *frames_sensor_{nullptr};
  sensor::Sensor *crc_errors_sensor_{nullptr};

  std::vector<ZoneSensor> zone_sensors_;
  std::vector<ZoneBinarySensor> zone_binary_sensors_;
};

}  // namespace esphome::roth_rs
