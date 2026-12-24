// Copyright 2026 Khalil Estell and the libhal contributors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

module hal.expander;

import std;

import hal;

import :canusb;
import :slcan;

namespace hal::expander::inline v2 {
namespace {
constexpr hal::byte carriage_return = '\r';
constexpr hal::byte bell = '\a';
}  // namespace

canusb::canusb(hal::ref<hal::serial> p_serial,
               std::span<hal::can_message> p_receive_buffer,
               hal::hertz p_baud_rate)
  : m_serial(p_serial)
  , m_receive_buffer(p_receive_buffer)
  , m_serial_count(p_serial->receive_count())
{
  if (p_receive_buffer.empty()) {
    throw hal::argument_out_of_domain(this);
  }
  reopen(p_baud_rate.numerical_value_in(mp_units::si::hertz));
}

void canusb::reopen(hal::u32 p_hertz)
{
  auto const rate = std::ranges::find(slcan::baud_rates, p_hertz);
  if (rate == slcan::baud_rates.end()) {
    throw hal::operation_not_supported(this);
  }
  auto const digit = static_cast<hal::byte>(
    '0' + std::distance(slcan::baud_rates.begin(), rate));

  // "C\r" closes the channel, "Sn\r" sets the rate that digit stands for, and
  // "O\r" opens the channel
  std::array const text{ static_cast<hal::byte>('C'),
                         carriage_return,
                         static_cast<hal::byte>('S'),
                         digit,
                         carriage_return,
                         static_cast<hal::byte>('O'),
                         carriage_return };
  m_serial->write({ text });
  m_baud_rate = p_hertz;
}

hal::hertz canusb::driver_baud_rate()
{
  return m_baud_rate * mp_units::si::unit_symbols::Hz;
}

void canusb::driver_send(hal::can_message const& p_message)
{
  m_serial->write({ slcan::encode(p_message).span() });
}

hal::circular_span<hal::can_message const> canusb::driver_receive_buffer()
{
  if (m_interrupt == nullptr) {
    read_serial();
  }
  return std::span<hal::can_message const>(m_receive_buffer);
}

hal::usize canusb::driver_receive_count()
{
  if (m_interrupt == nullptr) {
    read_serial();
  }
  auto const count = m_receive_count;
  // Pairs with the fence in accept(): the messages that this count covers are
  // visible to the caller, also if they were received on another core
  std::atomic_thread_fence(std::memory_order_acquire);
  return count;
}

void canusb::read_serial()
{
  auto const buffer = m_serial->receive_buffer();
  auto const count = m_serial->receive_count();

  // Unsigned, so it is right across the count's wrap
  auto unread = count - m_serial_count;
  if (unread > buffer.size()) {
    // The port wrote over bytes that hadn't been read. Read the newest, and
    // start a new line: the one in progress lost its beginning.
    m_serial_count = count - buffer.size();
    m_line_size = 0;
    unread = buffer.size();
  }

  for (hal::usize index = 0; index < unread; index++) {
    accept(buffer[m_serial_count + index]);
  }
  m_serial_count = count;
}

void canusb::accept(hal::byte p_character)
{
  // The device answers a command that failed with a bell alone, without a
  // carriage return, so a bell ends a line too
  if (p_character == bell) {
    m_line_size = 0;
    return;
  }

  if (p_character != carriage_return) {
    // One past the buffer's end marks a line too long to be a frame
    if (m_line_size <= m_line.size()) {
      if (m_line_size < m_line.size()) {
        m_line[m_line_size] = p_character;
      }
      m_line_size++;
    }
    return;
  }

  // Replies to commands, such as a lone carriage return or `V1013`, aren't
  // frames, so decode() drops them
  if (m_line_size <= m_line.size()) {
    auto const message =
      slcan::decode(std::span<hal::byte const>(m_line).first(m_line_size));
    if (message) {
      auto const count = m_receive_count;
      m_receive_buffer[count % m_receive_buffer.size()] = *message;
      // Pairs with the fence in driver_receive_count()
      std::atomic_thread_fence(std::memory_order_release);
      m_receive_count = count + 1;
      if (m_interrupt != nullptr) {
        m_interrupt->report(*message);
      }
    }
  }
  m_line_size = 0;
}

canusb::bus_manager::bus_manager(hal::ref<canusb> p_canusb)
  : m_canusb(p_canusb)
{
}

void canusb::bus_manager::driver_baud_rate(hal::u32 p_hertz)
{
  m_canusb->reopen(p_hertz);
}

void canusb::bus_manager::driver_filter_mode(hal::can_message_acceptance)
{
}

void canusb::bus_manager::driver_on_bus_off(
  hal::can_bus_off_callback& p_callback)
{
  if (m_bus_off_callback != nullptr) {
    throw hal::subscription_busy(this);
  }
  m_bus_off_callback = &p_callback;
}

void canusb::bus_manager::driver_clear_bus_off() noexcept
{
  m_bus_off_callback = nullptr;
}

void canusb::bus_manager::driver_bus_on()
{
}

canusb::interrupt::serial_callback::serial_callback(canusb& p_canusb)
  : m_canusb(&p_canusb)
{
}

void canusb::interrupt::serial_callback::callback(hal::serial_event) noexcept
{
  m_canusb->read_serial();
}

canusb::interrupt::interrupt(hal::ref<canusb> p_canusb,
                             hal::ref<hal::serial_interrupt> p_serial_interrupt)
  : m_canusb(p_canusb)
  , m_serial_interrupt(p_serial_interrupt)
  , m_serial_callback(*p_canusb)
{
}

canusb::interrupt::~interrupt()
{
  // Another interrupt object may be the one with the subscriber
  if (m_canusb->m_interrupt == this) {
    driver_clear_receive();
  }
}

void canusb::interrupt::driver_on_receive(hal::can_receive_callback& p_callback,
                                          hal::can_receive_filter p_filter)
{
  if (m_canusb->m_interrupt != nullptr) {
    throw hal::subscription_busy(this);
  }
  // Messages from before the subscription aren't reported
  m_canusb->read_serial();

  m_callback = &p_callback;
  m_filter = p_filter;
  // From here on, only the serial port's callback reads the serial port
  m_canusb->m_interrupt = this;
  try {
    m_subscription = m_serial_interrupt->on_receive(
      m_serial_callback,
      hal::serial_event::idle | hal::serial_event::high_water);
  } catch (...) {
    m_canusb->m_interrupt = nullptr;
    throw;
  }
}

void canusb::interrupt::driver_clear_receive() noexcept
{
  // First, so that nothing else reads the serial port after this
  m_subscription.reset();
  m_canusb->m_interrupt = nullptr;
}

void canusb::interrupt::report(hal::can_message const& p_message)
{
  if (m_filter.matches(p_message)) {
    m_callback->callback(p_message);
  }
}
}  // namespace hal::expander::inline v2
