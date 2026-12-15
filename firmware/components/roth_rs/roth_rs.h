#pragma once

#include <cmath>
#include <deque>
#include <string>
#include <vector>

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/climate/climate.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/uart/uart.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"

namespace esphome::roth_rs {

class RothClimate;

// Decoder for the controller -> module line of the Roth/TECH RS bus, and optionally an
// emulation of the internet module (address FFF4) on the module -> controller line.
//
// Frame: 02 26 | address (2) | blocks | 02 18 | CRC-16 (2), all big-endian.
// Block: command (2) | length (2) | data, padded to a multiple of 4.
//
// The controller is the master: it sends a frame every ~30 ms and the module answers each one.
// Every frame carries two channels: the sender's own data, and an acknowledgement of the other
// side's data. Controller data travels in 0x1788 blocks, module data in 0x0400 blocks; each side
// acknowledges in the other side's block type.
//   data   03 02                      nothing to send
//          01 01 00 00 00 CC LL LL    header: a message of class CC and LLLL bytes follows
//          03 01 <payload>            a fragment of the message (text: <LISTWY|...>, <X|...>)
//          03 01                      end of message
//   ack    04 00 00 00 FF FF          nothing to acknowledge
//          02 01 FF FF                header received
//          04 HH LL FL FF FF          HHLL bytes received so far; FL 03 = complete, 01 = more
// With no module answering, the controller sends a probe every 3 s, a frame with an empty ack
// block. The module answers it with a hello (class 01) and its status (class 50); only then does
// the controller send <INIT|6|1|ROTH> and dump every zone.
class RothRS : public PollingComponent, public uart::UARTDevice {
 public:
  void setup() override;
  void loop() override;
  void update() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_frames_sensor(sensor::Sensor *sensor) { this->frames_sensor_ = sensor; }
  void set_crc_errors_sensor(sensor::Sensor *sensor) { this->crc_errors_sensor_ = sensor; }
  void set_tx_pin(int pin) { this->tx_pin_ = pin; }
  // field: position in a type-101 object after "id,parent,101,"; value is multiplied by scale.
  void add_zone_sensor(uint16_t zone, uint8_t field, float scale, sensor::Sensor *sensor) {
    this->zone_sensors_.push_back({zone, field, scale, sensor});
  }
  void add_zone_binary_sensor(uint16_t zone, uint8_t field, binary_sensor::BinarySensor *sensor) {
    this->zone_binary_sensors_.push_back({zone, field, sensor});
  }
  void add_climate(RothClimate *climate) { this->climates_.push_back(climate); }

  // Act as the internet module (answer the controller). On from boot when there's no switch for it;
  // never on while the Roth WiFi module is plugged into the same bus.
  void set_emulate_at_boot(bool emulate) { this->emulate_at_boot_ = emulate; }
  void set_emulate(bool emulate);
  bool is_emulating() const { return this->emulate_; }
  // Queue a text message (e.g. "<X|1.2.13|2356,3,0,220,0>") for the controller.
  void queue_text(const std::string &text);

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
  struct Outgoing {
    uint8_t cls;
    std::vector<uint8_t> payload;
  };
  enum class Ack { NONE, HEADER, FRAGMENT };
  enum class TxState { IDLE, WAIT_HEADER_ACK, WAIT_FRAGMENT_ACK };

  void handle_byte_(uint8_t byte);
  bool try_frame_();
  void handle_text_(const uint8_t *data, size_t len);
  void handle_message_(const std::string &message);
  void handle_object_(const std::string &object);

  void reply_(const std::vector<uint8_t> &frame, bool probe, Ack their_ack, uint16_t their_count,
              bool header_acked, int fragment_acked, bool fragment_done);
  void queue_(uint8_t cls, std::vector<uint8_t> payload);
  void send_frame_(std::vector<uint8_t> &frame);
  void attach_tx_(bool attach);

  // Largest frame seen is ~170 bytes; give up on anything much longer.
  static constexpr size_t MAX_FRAME = 320;
  static constexpr size_t MAX_MESSAGE = 4096;
  static constexpr size_t MAX_FRAGMENT = 0x86;  // payload bytes per 03 01 fragment, as the controller sends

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
  std::vector<RothClimate *> climates_;

  // Emulation state.
  int tx_pin_{-1};
  bool emulate_{false};
  bool emulate_at_boot_{false};
  bool tx_attached_{false};
  uint32_t tx_release_at_{0};
  HighFrequencyLoopRequester high_freq_;
  uint32_t replies_{0};
  uint32_t last_frame_at_{0};
  uint32_t last_status_at_{0};
  uint8_t status_round_{0};
  bool hello_done_{false};
  // Their channel: the message the controller is sending us.
  uint16_t rx_total_{0};
  uint16_t rx_count_{0};
  // Our channel.
  std::deque<Outgoing> outbox_;
  TxState tx_state_{TxState::IDLE};
  size_t tx_offset_{0};
  uint8_t tx_wait_{0};
};

// One zone as a thermostat. State from the zone's type-101 object (idx, temp×10, setpoint×10,
// heating, ?, signal, battery, ?, ?, humidity) and its type-102 object (mode, 6100, setpoint×10, 0),
// which also gives the object id and mode a setpoint write needs:
//   <X|1.2.13|<102 id>,<mode>,0,<setpoint×10>,0>
class RothClimate : public climate::Climate, public Parented<RothRS> {
 public:
  // Zones always heat; until the zone's first update its values are unknown, not "off".
  RothClimate() {
    this->mode = climate::CLIMATE_MODE_HEAT;
    this->action = climate::CLIMATE_ACTION_IDLE;
    this->current_temperature = NAN;
    this->target_temperature = NAN;
    this->current_humidity = NAN;
  }
  void set_zone(uint16_t zone) { this->zone_ = zone; }
  uint16_t get_zone() const { return this->zone_; }
  // From the bus.
  void update_state(float temperature, float target, bool heating, float humidity);
  void update_setpoint_object(uint16_t object, int mode, float target);

 protected:
  climate::ClimateTraits traits() override;
  void control(const climate::ClimateCall &call) override;

  uint16_t zone_{0};
  uint16_t setpoint_object_{0};  // 0 until the controller has sent the zone's type-102 object
  int mode_{0};
};

class EmulateSwitch : public switch_::Switch, public Parented<RothRS> {
 protected:
  void write_state(bool state) override {
    this->parent_->set_emulate(state);
    this->publish_state(this->parent_->is_emulating());
  }
};

}  // namespace esphome::roth_rs
