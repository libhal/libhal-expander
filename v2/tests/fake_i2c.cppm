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
}  // namespace test
