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

#include <boost/ut.hpp>

import std;

import hal;
import hal.expander;
import test_expander;

namespace {
void constructor_test()
{
  using namespace boost::ut;

  "tca9548a() takes the default address and talks to nothing"_test = []() {
    // Setup
    test::fake_i2c i2c;

    // Exercise
    hal::expander::tca9548a mux(i2c);

    // Verify
    expect(that % true == i2c.calls.empty());
  };

  "tca9548a() accepts 0x70 through 0x77"_test = []() {
    // Setup
    test::fake_i2c i2c;

    // Exercise and verify
    for (hal::byte address = 0x70; address <= 0x77; address++) {
      expect(nothrow([&] { hal::expander::tca9548a mux(i2c, address); }));
    }
  };

  "tca9548a() rejects addresses outside 0x70 through 0x77"_test = []() {
    // Setup
    test::fake_i2c i2c;

    // Exercise and verify
    for (hal::byte address : { 0x00, 0x08, 0x48, 0x6F, 0x78, 0x7F }) {
      expect(throws<hal::argument_out_of_domain>(
        [&] { hal::expander::tca9548a mux(i2c, address); }))
        << "address" << static_cast<int>(address);
    }
  };
}

void set_ports_test()
{
  using namespace boost::ut;

  "set_ports() writes the bitset as one control byte"_test = []() {
    // Setup
    test::fake_i2c i2c;
    hal::expander::tca9548a mux(i2c, 0x72);

    // Exercise
    mux.set_ports(0b1010'0101);

    // Verify
    expect(that % 1U == i2c.calls.size());
    expect(that % 0x72 == i2c.calls[0].address);
    expect(that % std::vector<hal::byte>{ 0b1010'0101 } ==
           i2c.calls[0].written);
    expect(that % 0U == i2c.calls[0].read_size);
  };

  "set_ports() with nothing set disconnects every bus"_test = []() {
    // Setup
    test::fake_i2c i2c;
    hal::expander::tca9548a mux(i2c);

    // Exercise
    mux.set_ports({});

    // Verify
    expect(that % std::vector<hal::byte>{ 0 } == i2c.calls[0].written);
  };

  "set_ports() throws no_such_device when the mux is missing"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.missing_address = hal::expander::tca9548a::default_address;
    hal::expander::tca9548a mux(i2c);

    // Exercise and verify
    expect(throws<hal::no_such_device>([&] { mux.set_ports(1); }));
  };
}

void get_ports_status_test()
{
  using namespace boost::ut;

  "get_ports_status() reads the control register"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0b0001'0010 };
    hal::expander::tca9548a mux(i2c, 0x71);

    // Exercise
    auto const ports = mux.get_ports_status();

    // Verify
    expect(that % 0b0001'0010U == ports.to_ulong());
    expect(that % 1U == i2c.calls.size());
    expect(that % 0x71 == i2c.calls[0].address);
    expect(that % true == i2c.calls[0].written.empty());
    expect(that % 1U == i2c.calls[0].read_size);
  };
}
}  // namespace

int main()
{
  constructor_test();
  set_ports_test();
  get_ports_status_test();
}
