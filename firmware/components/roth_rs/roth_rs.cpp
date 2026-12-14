#include "roth_rs.h"

#include <cmath>
#include <cstdlib>

#include "esphome/core/log.h"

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

void RothRS::loop() {
  uint8_t byte;
  while (this->available() && this->read_byte(&byte)) {
    this->bytes_++;
    this->handle_byte_(byte);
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
  size_t i = 4;
  while (i + 4 <= end) {
    const uint16_t cmd = (f[i] << 8) | f[i + 1];
    const uint16_t len = (f[i + 2] << 8) | f[i + 3];
    const size_t data = i + 4;
    if (data + len > end)
      break;
    if (cmd == 0x1788 && len > 2 && f[data] == 0x03 && f[data + 1] == 0x01)
      this->handle_text_(&f[data + 2], len - 2);
    i = data + ((len + 3) / 4) * 4;
  }
  return true;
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
    ESP_LOGV(TAG, "Message: %s", message.c_str());
    return;
  }
  ESP_LOGD(TAG, "Message: %s", message.c_str());
  // <LISTWY|version|flag|object|object|...>
  const std::vector<std::string> parts = split(message.substr(1, message.size() - 2), '|');
  for (size_t i = 3; i < parts.size(); i++)
    this->handle_object_(parts[i]);
}

void RothRS::handle_object_(const std::string &object) {
  // id,parent,type,fields...  Zone state is type 101.
  const std::vector<std::string> parts = split(object, ',');
  if (parts.size() < 3 || parts[2] != "101")
    return;
  const long zone = std::strtol(parts[0].c_str(), nullptr, 10);

  auto field = [&](uint8_t index, long *value) {
    const size_t pos = 3 + index;
    if (pos >= parts.size())
      return false;
    char *end;
    *value = std::strtol(parts[pos].c_str(), &end, 10);
    return end != parts[pos].c_str();
  };

  long temp, setpoint, heating, humidity, battery;
  if (field(1, &temp) && field(2, &setpoint) && field(3, &heating) && field(6, &battery) && field(9, &humidity)) {
    ESP_LOGI(TAG, "Zone %ld: %.1f °C, setpoint %.1f °C, heating %ld, humidity %ld %%, battery %ld %%", zone,
             temp / 10.0f, setpoint / 10.0f, heating, humidity, battery);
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
  ESP_LOGD(TAG, "Bytes: %u, frames OK: %u, CRC errors: %u", (unsigned) this->bytes_, (unsigned) this->frames_,
           (unsigned) this->crc_errors_);
  if (this->frames_sensor_ != nullptr)
    this->frames_sensor_->publish_state(this->frames_);
  if (this->crc_errors_sensor_ != nullptr)
    this->crc_errors_sensor_->publish_state(this->crc_errors_);
}

void RothRS::dump_config() {
  ESP_LOGCONFIG(TAG, "Roth RS bus (listen-only):");
  ESP_LOGCONFIG(TAG, "  Zone sensors: %u, binary sensors: %u", (unsigned) this->zone_sensors_.size(),
                (unsigned) this->zone_binary_sensors_.size());
  LOG_UPDATE_INTERVAL(this);
}

}  // namespace esphome::roth_rs
