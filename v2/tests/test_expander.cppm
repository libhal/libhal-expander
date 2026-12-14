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

export module test_expander;

import std;

import hal;
import scatter_span;

export namespace test {
/// One call to `hal::i2c::transaction()`
struct i2c_call
{
  hal::byte address{};
  std::vector<hal::byte> written;
  std::size_t read_size{};
};

/**
 * @brief I2C bus that records what drivers send and answers reads with queued
 * bytes
 */
class fake_i2c : public hal::i2c
{
public:
  /// Every transaction, in order
  std::vector<i2c_call> calls;
  /// Bytes handed to reads, front first. Reads past the end get zeros.
  std::deque<hal::byte> read_queue;
  /// Transactions to this address throw `hal::no_such_device`
  std::optional<hal::byte> missing_address;

  ~fake_i2c() = default;

private:
  void driver_transaction(hal::byte p_address,
                          mem::scatter_span<hal::byte const> p_data_out,
                          mem::scatter_span<hal::byte> p_data_in) override
  {
    i2c_call call;
    call.address = p_address;
    for (auto const element : p_data_out) {
      call.written.push_back(element);
    }
    for (auto& element : p_data_in) {
      element = read_queue.empty() ? hal::byte{ 0 } : read_queue.front();
      if (not read_queue.empty()) {
        read_queue.pop_front();
      }
      call.read_size++;
    }
    calls.push_back(std::move(call));

    if (missing_address and *missing_address == p_address) {
      throw hal::no_such_device(p_address, this);
    }
  }
};

/**
 * @brief Serial port that records what is written to it and lets a test make
 * bytes arrive
 */
class fake_serial : public hal::serial
{
public:
  /// What each call to `write()` sent, as text
  std::vector<std::string> writes;

  /// @param p_capacity - the size of the receive buffer
  explicit fake_serial(std::size_t p_capacity = 256)
    : m_buffer(p_capacity)
  {
  }

  /// Make bytes arrive, as if the port received them
  void receive(std::string_view p_text)
  {
    for (char const character : p_text) {
      m_buffer[m_count % m_buffer.size()] = static_cast<hal::byte>(character);
      m_count++;
    }
  }

  ~fake_serial() = default;

private:
  void driver_configure(settings const&) override
  {
  }

  void driver_write(mem::scatter_span<hal::byte const> p_data) override
  {
    std::string text;
    for (auto const element : p_data) {
      text.push_back(static_cast<char>(element));
    }
    writes.push_back(std::move(text));
  }

  hal::circular_span<hal::byte const> driver_receive_buffer() override
  {
    return std::span<hal::byte const>(m_buffer);
  }

  hal::usize driver_receive_count() override
  {
    return m_count;
  }

  std::vector<hal::byte> m_buffer;
  hal::usize m_count = 0;
};

/**
 * @brief Waiter that records how long it was asked to sleep, and doesn't
 */
class recording_waiter : public hal::blocking_waiter
{
public:
  /// Every duration passed to `sleep_for()`, in order
  std::vector<hal::time_duration> sleeps;

private:
  void driver_notify() noexcept override
  {
  }

  void driver_block() override
  {
  }

  bool driver_block_for(hal::time_duration) override
  {
    return true;
  }

  void driver_sleep_for(hal::time_duration p_duration) override
  {
    sleeps.push_back(p_duration);
  }

  void driver_clear() noexcept override
  {
  }
};

/// The waiter that `waiter_guard` installs
inline recording_waiter installed_waiter;

/// Installs `installed_waiter` as the waiter provider for the guard's
/// lifetime, empty, and restores the previous provider after
class waiter_guard
{
public:
  waiter_guard()
    : m_previous(hal::set_waiter_provider(&provider))
  {
    installed_waiter = recording_waiter{};
  }

  waiter_guard(waiter_guard const&) = delete;
  waiter_guard& operator=(waiter_guard const&) = delete;

  ~waiter_guard()
  {
    hal::set_waiter_provider(m_previous);
  }

private:
  static hal::blocking_waiter& provider()
  {
    return installed_waiter;
  }

  hal::waiter_provider m_previous;
};
}  // namespace test
