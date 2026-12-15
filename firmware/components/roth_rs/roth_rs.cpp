#include "roth_rs.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "esphome/components/uart/uart_component_esp_idf.h"
#include "esphome/core/log.h"

#include <driver/gpio.h>
#include <driver/uart.h>
#include <esp_rom_gpio.h>
#include <soc/gpio_sig_map.h>

namespace esphome::roth_rs {

static const char *const TAG = "roth_rs";

// CRC-16/MCRF4XX: init 0xFFFF, reflected poly 0x8408, no final XOR.
static uint16_t crc16(const uint8_t *data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++)
      crc = (crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1;
  }
  return crc;
}

// Class 50 status records the Roth WiFi module sends (capture 05a): TLV entries of
// length, register (little-endian), value. 0x2A = 5060 (ST-5060), 0x2B = "4148", 0x14 = MAC?
static const uint8_t STATUS_STARTUP[] = {
    0x04, 0x15, 0x00, 0x03, 0x22, 0x0A, 0x14, 0x00, 0x04, 0x78, 0x63, 0xBE, 0xA8, 0x24, 0x00, 0x00, 0x0A, 0x16,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x28, 0x00, 0x61, 0x00, 0x00, 0x00, 0x06, 0x2A,
    0x00, 0xC4, 0x13, 0x00, 0x00, 0x03, 0x1E, 0x00, 0x01, 0x06, 0x2B, 0x00, 0x34, 0x31, 0x34, 0x38, 0x03, 0x01,
    0x00, 0x01, 0x06, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x04,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x05, 0x00, 0x08, 0x08, 0x08, 0x08, 0x03, 0x0A, 0x00, 0x01};
static const uint8_t STATUS_2B[] = {0x06, 0x2B, 0x00, 0x34, 0x31, 0x34, 0x38};  // every 10 s
static const uint8_t STATUS_1E[] = {0x03, 0x1E, 0x00, 0x01};                    // every ~25 s
static constexpr uint8_t CLASS_HELLO = 0x01;
static constexpr uint8_t CLASS_STATUS = 0x50;
static constexpr uint8_t CLASS_TEXT = 0x49;

static std::vector<std::string> split(const std::string &text, char sep) {
  std::vector<std::string> parts;
  size_t start = 0;
  while (true) {
    size_t end = text.find(sep, start);
    parts.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
    if (end == std::string::npos)
      return parts;
    start = end + 1;
  }
}

void RothRS::setup() {
  if (this->tx_pin_ >= 0)
    this->attach_tx_(false);  // released: the transistor is off and pin 1 is left to the controller
  if (this->emulate_at_boot_)
    this->set_emulate(true);
}

void RothRS::loop() {
  uint8_t byte;
  while (this->available() && this->read_byte(&byte)) {
    this->bytes_++;
    this->handle_byte_(byte);
  }

  if (this->tx_attached_ && millis() >= this->tx_release_at_) {
    this->flush();
    this->attach_tx_(false);
  }
  if (!this->emulate_)
    return;
  const uint32_t now = millis();
  if (this->hello_done_ && now - this->last_frame_at_ > 10000) {
    ESP_LOGW(TAG, "Controller silent for 10 s, waiting for its probe");
    this->hello_done_ = false;
  }
  if (this->hello_done_ && this->outbox_.empty() && now - this->last_status_at_ >= 10000) {
    this->last_status_at_ = now;
    if (++this->status_round_ % 3 == 0) {
      this->queue_(CLASS_STATUS, std::vector<uint8_t>(STATUS_1E, STATUS_1E + sizeof(STATUS_1E)));
    } else {
      this->queue_(CLASS_STATUS, std::vector<uint8_t>(STATUS_2B, STATUS_2B + sizeof(STATUS_2B)));
    }
  }
}

void RothRS::handle_byte_(uint8_t byte) {
  // Hunt for the 02 26 start.
  if (this->frame_.empty()) {
    if (byte == 0x02)
      this->frame_.push_back(byte);
    return;
  }
  if (this->frame_.size() == 1) {
    this->frame_.clear();
    if (byte == 0x26) {
      this->frame_.push_back(0x02);
      this->frame_.push_back(byte);
    } else if (byte == 0x02) {
      this->frame_.push_back(byte);
    }
    return;
  }

  this->frame_.push_back(byte);
  const size_t n = this->frame_.size();
  // A frame ends with 02 18 at an even offset, then two CRC bytes. "02 18" can also occur
  // inside the data, so a failed CRC here just means: keep reading.
  if (n >= 8 && n % 2 == 0 && this->frame_[n - 4] == 0x02 && this->frame_[n - 3] == 0x18 && this->try_frame_()) {
    this->frame_.clear();
    return;
  }
  if (n >= MAX_FRAME) {
    this->crc_errors_++;
    ESP_LOGV(TAG, "No valid frame end within %u bytes, resyncing", (unsigned) MAX_FRAME);
    this->frame_.clear();
  }
}

bool RothRS::try_frame_() {
  const std::vector<uint8_t> &f = this->frame_;
  const size_t n = f.size();
  const uint16_t received = (f[n - 2] << 8) | f[n - 1];
  if (crc16(f.data(), n - 4) != received)
    return false;
  this->frames_++;

  // Walk the blocks between the address and the 02 18 marker.
  const size_t end = n - 4;
  bool probe = false;
  Ack their_ack = Ack::NONE;   // what we owe the controller for its channel
  bool header_acked = false;   // the controller's ack of our channel
  int fragment_acked = -1;
  bool fragment_done = false;
  size_t i = 4;
  while (i + 4 <= end) {
    const uint16_t cmd = (f[i] << 8) | f[i + 1];
    const uint16_t len = (f[i + 2] << 8) | f[i + 3];
    const size_t data = i + 4;
    // The probe: an ack block header with no ack in it, straight followed by the data block.
    if (cmd == 0x0400 && data + 2 <= end && f[data] == 0x17 && f[data + 1] == 0x88) {
      probe = true;
      i = data;
      continue;
    }
    if (data + len > end)
      break;
    if (cmd == 0x0400) {
      if (len == 4 && f[data] == 0x02 && f[data + 1] == 0x01) {
        header_acked = true;
      } else if (len == 6 && f[data] == 0x04 && (f[data + 1] | f[data + 2] | f[data + 3]) != 0) {
        fragment_acked = (f[data + 1] << 8) | f[data + 2];
        fragment_done = f[data + 3] == 0x03;
      }
    } else if (cmd == 0x1788) {
      if (len == 8 && f[data] == 0x01 && f[data + 1] == 0x01) {
        this->rx_total_ = (f[data + 6] << 8) | f[data + 7];
        this->rx_count_ = 0;
        their_ack = Ack::HEADER;
      } else if (len > 2 && f[data] == 0x03 && f[data + 1] == 0x01) {
        this->handle_text_(&f[data + 2], len - 2);
        this->rx_count_ += len - 2;
        their_ack = Ack::FRAGMENT;
      }
    }
    i = data + ((len + 3) / 4) * 4;
  }
  if (this->emulate_)
    this->reply_(f, probe, their_ack, this->rx_count_, header_acked, fragment_acked, fragment_done);
  return true;
}

void RothRS::reply_(const std::vector<uint8_t> &frame, bool probe, Ack their_ack, uint16_t their_count,
                    bool header_acked, int fragment_acked, bool fragment_done) {
  this->last_frame_at_ = millis();
  if (probe && !this->hello_done_) {
    ESP_LOGI(TAG, "Controller probe: answering with hello and status");
    this->outbox_.clear();
    this->tx_state_ = TxState::IDLE;
    this->queue_(CLASS_HELLO, {0x00});
    this->queue_(CLASS_STATUS, std::vector<uint8_t>(STATUS_STARTUP, STATUS_STARTUP + sizeof(STATUS_STARTUP)));
  }

  std::vector<uint8_t> out = {0x02, 0x26, frame[2], frame[3]};
  if (!probe) {
    switch (their_ack) {
      case Ack::NONE:
        out.insert(out.end(), {0x17, 0x88, 0x00, 0x06, 0x04, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00});
        break;
      case Ack::HEADER:
        out.insert(out.end(), {0x17, 0x88, 0x00, 0x04, 0x02, 0x01, 0xFF, 0xFF});
        break;
      case Ack::FRAGMENT: {
        const uint8_t flag = their_count >= this->rx_total_ ? 0x03 : 0x01;
        out.insert(out.end(), {0x17, 0x88, 0x00, 0x06, 0x04, (uint8_t) (their_count >> 8), (uint8_t) their_count, flag,
                               0xFF, 0xFF, 0x00, 0x00});
        break;
      }
    }
  }

  // Our channel.
  std::vector<uint8_t> data = {0x03, 0x02};  // nothing to send
  auto fragment = [&]() {
    const Outgoing &msg = this->outbox_.front();
    const size_t len = std::min(MAX_FRAGMENT, msg.payload.size() - this->tx_offset_);
    data = {0x03, 0x01};
    data.insert(data.end(), msg.payload.begin() + this->tx_offset_, msg.payload.begin() + this->tx_offset_ + len);
  };
  auto waited_too_long = [&]() {
    if (++this->tx_wait_ < 50)
      return;
    ESP_LOGW(TAG, "No ack for class %02X message, dropped", this->outbox_.front().cls);
    this->outbox_.pop_front();
    this->tx_state_ = TxState::IDLE;
  };
  switch (this->tx_state_) {
    case TxState::IDLE:
      if (!this->outbox_.empty()) {
        const Outgoing &msg = this->outbox_.front();
        const uint16_t len = msg.payload.size();
        data = {0x01, 0x01, 0x00, 0x00, 0x00, msg.cls, (uint8_t) (len >> 8), (uint8_t) len};
        this->tx_state_ = TxState::WAIT_HEADER_ACK;
        this->tx_wait_ = 0;
      }
      break;
    case TxState::WAIT_HEADER_ACK:
      if (header_acked) {
        this->tx_offset_ = 0;
        fragment();
        this->tx_state_ = TxState::WAIT_FRAGMENT_ACK;
        this->tx_wait_ = 0;
      } else {
        waited_too_long();
      }
      break;
    case TxState::WAIT_FRAGMENT_ACK:
      if (fragment_acked >= 0) {
        const Outgoing &msg = this->outbox_.front();
        if (fragment_done || (size_t) fragment_acked >= msg.payload.size()) {
          data = {0x03, 0x01};  // end of message
          if (msg.cls == CLASS_HELLO) {
            ESP_LOGI(TAG, "Controller acknowledged hello");
            this->hello_done_ = true;
            this->last_status_at_ = millis();
          } else if (msg.cls == CLASS_TEXT) {
            ESP_LOGI(TAG, "Controller acknowledged text message");
          }
          this->outbox_.pop_front();
          this->tx_state_ = TxState::IDLE;
        } else {
          this->tx_offset_ = fragment_acked;
          fragment();
          this->tx_wait_ = 0;
        }
      } else {
        waited_too_long();
      }
      break;
  }
  out.insert(out.end(), {0x04, 0x00, (uint8_t) (data.size() >> 8), (uint8_t) data.size()});
  out.insert(out.end(), data.begin(), data.end());
  while (out.size() % 4 != 0)
    out.push_back(0x00);
  this->send_frame_(out);
}

void RothRS::send_frame_(std::vector<uint8_t> &frame) {
  const uint16_t crc = crc16(frame.data(), frame.size());
  frame.insert(frame.end(), {0x02, 0x18, (uint8_t) (crc >> 8), (uint8_t) crc});
  if (!this->tx_attached_) {
    this->attach_tx_(true);
    delayMicroseconds(500);  // a few bit times of idle before the start bit
  }
  this->write_array(frame);
  // 10 bits per byte at 9600 baud, plus a margin, then release the line again.
  this->tx_release_at_ = millis() + frame.size() * 10000 / 9600 + 3;
  this->replies_++;
}

void RothRS::attach_tx_(bool attach) {
  const auto pin = static_cast<gpio_num_t>(this->tx_pin_);
  if (attach) {
    const auto uart_num =
        static_cast<uart_port_t>(static_cast<uart::IDFUARTComponent *>(this->parent_)->get_hw_serial_number());
    uart_set_pin(uart_num, this->tx_pin_, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
  } else {
    gpio_set_level(pin, 0);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    esp_rom_gpio_connect_out_signal(this->tx_pin_, SIG_GPIO_OUT_IDX, false, false);
    gpio_set_level(pin, 0);
  }
  this->tx_attached_ = attach;
}

void RothRS::queue_(uint8_t cls, std::vector<uint8_t> payload) {
  this->outbox_.push_back({cls, std::move(payload)});
}

void RothRS::queue_text(const std::string &text) {
  if (!this->emulate_) {
    ESP_LOGW(TAG, "Not emulating the module, can't send %s", text.c_str());
    return;
  }
  ESP_LOGI(TAG, "Queued: %s", text.c_str());
  this->queue_(CLASS_TEXT, std::vector<uint8_t>(text.begin(), text.end()));
}

void RothRS::set_emulate(bool emulate) {
  if (emulate && this->tx_pin_ < 0) {
    ESP_LOGW(TAG, "No tx_pin configured, can't emulate the module");
    return;
  }
  if (emulate == this->emulate_)
    return;
  ESP_LOGI(TAG, "Module emulation %s", emulate ? "ON" : "OFF");
  this->emulate_ = emulate;
  this->outbox_.clear();
  this->tx_state_ = TxState::IDLE;
  this->hello_done_ = false;
  this->rx_total_ = this->rx_count_ = 0;
  if (emulate) {
    this->high_freq_.start();  // answer within a few ms, like the module
  } else {
    this->high_freq_.stop();
    if (this->tx_attached_) {
      this->flush();
      this->attach_tx_(false);
    }
  }
}

void RothRS::handle_text_(const uint8_t *data, size_t len) {
  for (size_t i = 0; i < len; i++) {
    const char c = static_cast<char>(data[i]);
    if (c == '<') {
      this->message_.clear();
      this->in_message_ = true;
    }
    if (!this->in_message_)
      continue;
    this->message_ += c;
    if (c == '>') {
      this->handle_message_(this->message_);
      this->message_.clear();
      this->in_message_ = false;
    } else if (this->message_.size() >= MAX_MESSAGE) {
      ESP_LOGW(TAG, "Message longer than %u bytes, dropped", (unsigned) MAX_MESSAGE);
      this->message_.clear();
      this->in_message_ = false;
    }
  }
}

void RothRS::handle_message_(const std::string &message) {
  if (message.rfind("<LISTWY|", 0) != 0) {
    if (this->emulate_) {
      ESP_LOGI(TAG, "Message: %.200s%s", message.c_str(), message.size() > 200 ? "..." : "");
    } else {
      ESP_LOGV(TAG, "Message: %s", message.c_str());
    }
    return;
  }
  ESP_LOGD(TAG, "Message: %s", message.c_str());
  // <LISTWY|version|flag|object|object|...>
  const std::vector<std::string> parts = split(message.substr(1, message.size() - 2), '|');
  for (size_t i = 3; i < parts.size(); i++)
    this->handle_object_(parts[i]);
}

void RothRS::handle_object_(const std::string &object) {
  // id,parent,type,fields...  Zone state is type 101, its writeable setpoint object type 102.
  const std::vector<std::string> parts = split(object, ',');
  if (parts.size() < 3)
    return;
  const bool state = parts[2] == "101", setpoint = parts[2] == "102";
  if (!state && !setpoint)
    return;
  const long id = std::strtol(parts[0].c_str(), nullptr, 10);
  const long parent = std::strtol(parts[1].c_str(), nullptr, 10);

  auto field = [&](uint8_t index, long *value) {
    const size_t pos = 3 + index;
    if (pos >= parts.size())
      return false;
    char *end;
    *value = std::strtol(parts[pos].c_str(), &end, 10);
    return end != parts[pos].c_str();
  };

  if (setpoint) {
    long mode, target;
    if (!field(0, &mode) || !field(2, &target))
      return;
    for (RothClimate *climate : this->climates_) {
      if (climate->get_zone() == parent) {
        ESP_LOGI(TAG, "Zone %ld: setpoint object %ld, mode %ld, setpoint %.1f °C", parent, id, mode, target / 10.0f);
        climate->update_setpoint_object(id, mode, target / 10.0f);
      }
    }
    return;
  }

  const long zone = id;
  long temp, target, heating, humidity, battery;
  if (field(1, &temp) && field(2, &target) && field(3, &heating) && field(6, &battery) && field(9, &humidity)) {
    ESP_LOGI(TAG, "Zone %ld: %.1f °C, setpoint %.1f °C, heating %ld, humidity %ld %%, battery %ld %%", zone,
             temp / 10.0f, target / 10.0f, heating, humidity, battery);
    for (RothClimate *climate : this->climates_) {
      if (climate->get_zone() == zone) {
        climate->update_state(temp <= -1000 ? NAN : temp / 10.0f, target <= -1000 ? NAN : target / 10.0f,
                              heating == 1, humidity < 0 ? NAN : (float) humidity);
      }
    }
  }

  for (const ZoneSensor &zs : this->zone_sensors_) {
    long raw;
    if (zs.zone != zone || !field(zs.field, &raw))
      continue;
    // Unused zones report -2000 for temperatures and -1/-2 for percentages.
    const bool invalid = raw <= -1000 || (zs.scale == 1.0f && raw < 0);
    zs.sensor->publish_state(invalid ? NAN : raw * zs.scale);
  }
  for (const ZoneBinarySensor &zb : this->zone_binary_sensors_) {
    long raw;
    if (zb.zone == zone && field(zb.field, &raw))
      zb.sensor->publish_state(raw == 1);
  }
}

void RothRS::update() {
  ESP_LOGD(TAG, "Bytes: %u, frames OK: %u, CRC errors: %u, replies: %u", (unsigned) this->bytes_,
           (unsigned) this->frames_, (unsigned) this->crc_errors_, (unsigned) this->replies_);
  if (this->emulate_)
    ESP_LOGI(TAG, "Emulating: frames %u, replies %u, hello %s, outbox %u", (unsigned) this->frames_,
             (unsigned) this->replies_, this->hello_done_ ? "done" : "pending", (unsigned) this->outbox_.size());
  if (this->frames_sensor_ != nullptr)
    this->frames_sensor_->publish_state(this->frames_);
  if (this->crc_errors_sensor_ != nullptr)
    this->crc_errors_sensor_->publish_state(this->crc_errors_);
}

void RothRS::dump_config() {
  ESP_LOGCONFIG(TAG, "Roth RS bus:");
  ESP_LOGCONFIG(TAG, "  Module emulation: %s (TX pin %d)", this->tx_pin_ >= 0 ? "available" : "not configured",
                this->tx_pin_);
  ESP_LOGCONFIG(TAG, "  Zone sensors: %u, binary sensors: %u", (unsigned) this->zone_sensors_.size(),
                (unsigned) this->zone_binary_sensors_.size());
  LOG_UPDATE_INTERVAL(this);
}

climate::ClimateTraits RothClimate::traits() {
  climate::ClimateTraits traits;
  traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE | climate::CLIMATE_SUPPORTS_ACTION |
                           climate::CLIMATE_SUPPORTS_CURRENT_HUMIDITY);
  traits.set_supported_modes({climate::CLIMATE_MODE_HEAT});
  // The controller's menu limits zone setpoints to 5.0–35.0 °C; the thermostats step 0.5.
  traits.set_visual_min_temperature(5.0f);
  traits.set_visual_max_temperature(35.0f);
  traits.set_visual_target_temperature_step(0.5f);
  traits.set_visual_current_temperature_step(0.1f);
  return traits;
}

void RothClimate::update_state(float temperature, float target, bool heating, float humidity) {
  this->mode = climate::CLIMATE_MODE_HEAT;
  this->current_temperature = temperature;
  this->target_temperature = target;
  this->action = heating ? climate::CLIMATE_ACTION_HEATING : climate::CLIMATE_ACTION_IDLE;
  this->current_humidity = humidity;
  this->publish_state();
}

void RothClimate::update_setpoint_object(uint16_t object, int mode, float target) {
  this->setpoint_object_ = object;
  this->mode_ = mode;
  this->mode = climate::CLIMATE_MODE_HEAT;
  this->target_temperature = target;
  this->publish_state();
}

void RothClimate::control(const climate::ClimateCall &call) {
  if (call.get_target_temperature().has_value()) {
    const float target = *call.get_target_temperature();
    if (this->setpoint_object_ == 0 || !this->parent_->is_emulating()) {
      ESP_LOGW(TAG, "Zone %u: can't set %.1f °C yet (%s)", this->zone_, target,
               this->setpoint_object_ == 0 ? "setpoint object not seen on the bus" : "not emulating the module");
    } else {
      char text[64];
      snprintf(text, sizeof(text), "<X|1.2.13|%u,%d,0,%d,0>", this->setpoint_object_, this->mode_,
               (int) lroundf(target * 10.0f));
      this->parent_->queue_text(text);
      // The controller confirms with the zone's type-102 object, which updates this again.
      this->target_temperature = target;
    }
  }
  this->publish_state();
}

}  // namespace esphome::roth_rs
