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
import scatter_span;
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

void i2c_adapter_test()
{
  using namespace boost::ut;
  using mux_type = hal::expander::tca9548a;
  using adapter = mux_type::i2c;

  static_assert(std::derived_from<adapter, hal::i2c>);
  static_assert(not std::is_copy_constructible_v<adapter>);
  static_assert(not std::is_move_constructible_v<adapter>);
  static_assert(not std::is_copy_constructible_v<mux_type>);
  static_assert(not std::is_move_constructible_v<mux_type>);

  "adapter reserves ports without touching the bus"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c);

    // Exercise and verify
    {
      adapter first(mux, 0b0000'0011);
      adapter second(mux, 0b1000'0000);
      expect(
        throws<hal::argument_out_of_domain>([&] { adapter empty(mux, 0x00); }));
      expect(throws<hal::device_or_resource_busy>(
        [&] { adapter overlap(mux, 0b0000'0110); }));
      // A rejected acquisition must not reserve its nonoverlapping bits.
      adapter third(mux, 0b0000'0100);
      expect(that % true == i2c.calls.empty());
    }
    adapter all(mux, 0xFF);
    expect(that % true == i2c.calls.empty());
  };

  "adapter destruction releases only its own ports"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c);
    adapter first(mux, 0x01);

    // Exercise
    {
      adapter second(mux, 0x02);
    }
    adapter second(mux, 0x02);

    // Verify
    expect(throws<hal::device_or_resource_busy>(
      [&] { adapter overlap(mux, 0x01); }));
  };

  "different muxes have independent port reservations"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type first_mux(i2c, 0x70);
    mux_type second_mux(i2c, 0x71);

    // Exercise
    adapter first(first_mux, 0xFF);
    adapter second(second_mux, 0xFF);

    // Verify
    expect(that % true == i2c.calls.empty());
  };

  "adapter selects its full mask and forwards a combined transaction"_test =
    [] {
      // Setup
      test::fake_i2c i2c;
      mux_type mux(i2c, 0x73);
      adapter bus(mux, 0b1000'0100);
      std::array<hal::byte, 2> const out{ 0x12, 0x34 };
      std::array<hal::byte, 2> in{};
      i2c.read_queue = { 0x56, 0x78 };

      // Exercise
      hal::i2c& device_bus = bus;
      device_bus.transaction(0x40, { out }, { in });

      // Verify
      expect(fatal(that % 2U == i2c.calls.size()));
      expect(that % 0x73 == i2c.calls[0].address);
      expect(that % std::vector<hal::byte>{ 0b1000'0100 } ==
             i2c.calls[0].written);
      expect(that % 0U == i2c.calls[0].read_size);
      expect(that % 0x40 == i2c.calls[1].address);
      expect(that % std::vector<hal::byte>{ 0x12, 0x34 } ==
             i2c.calls[1].written);
      expect(that % 2U == i2c.calls[1].read_size);
      expect(that % std::array<hal::byte, 2>{ 0x56, 0x78 } == in);
    };

  "adapter skips redundant selections and switches between owners"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c);
    adapter first(mux, 0x01);
    adapter second(mux, 0x02);

    // Exercise
    first.transaction(0x40, {}, {});
    first.transaction(0x41, {}, {});
    second.transaction(0x40, {}, {});
    first.transaction(0x40, {}, {});

    // Verify
    expect(fatal(that % 7U == i2c.calls.size()));
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[0].written);
    expect(that % 0x41 == i2c.calls[2].address);
    expect(that % std::vector<hal::byte>{ 0x02 } == i2c.calls[3].written);
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[5].written);
  };

  "manual selection updates the adapter cache"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c);
    adapter bus(mux, 0x01);

    // Exercise
    mux.set_ports(0x01);
    bus.transaction(0x40, {}, {});
    // Even a superset must be replaced: an extra bus may have a device
    // with the same address as the one behind this adapter.
    mux.set_ports(0x03);
    bus.transaction(0x40, {}, {});
    mux.set_ports(0x00);
    bus.transaction(0x40, {}, {});

    // Verify
    expect(fatal(that % 8U == i2c.calls.size()));
    expect(that % 0x40 == i2c.calls[1].address);
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[3].written);
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[6].written);
  };

  "reading the selection refreshes the adapter cache"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c);
    adapter bus(mux, 0x01);
    i2c.read_queue = { 0x01, 0x02 };

    // Exercise
    expect(that % 1UL == mux.get_ports_status().to_ulong());
    bus.transaction(0x40, {}, {});
    expect(that % 2UL == mux.get_ports_status().to_ulong());
    bus.transaction(0x40, {}, {});

    // Verify
    expect(fatal(that % 5U == i2c.calls.size()));
    expect(that % 0x40 == i2c.calls[1].address);
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[3].written);
  };

  "failed selection stops forwarding and is retried"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c);
    adapter bus(mux, 0x01);
    i2c.missing_address = mux_type::default_address;

    // Exercise
    expect(throws<hal::no_such_device>([&] { bus.transaction(0x40, {}, {}); }));
    expect(that % 1U == i2c.calls.size());
    i2c.missing_address.reset();
    bus.transaction(0x40, {}, {});

    // Verify
    expect(fatal(that % 3U == i2c.calls.size()));
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[1].written);
    expect(that % 0x40 == i2c.calls[2].address);
  };

  "failed manual selection invalidates an earlier cached selection"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c);
    adapter bus(mux, 0x01);
    bus.transaction(0x40, {}, {});
    i2c.missing_address = mux_type::default_address;

    // Exercise
    expect(throws<hal::no_such_device>([&] { mux.set_ports(0x02); }));
    i2c.missing_address.reset();
    bus.transaction(0x40, {}, {});

    // Verify
    expect(fatal(that % 5U == i2c.calls.size()));
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[3].written);
  };

  "failed selection read invalidates an earlier cached selection"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c);
    adapter bus(mux, 0x01);
    bus.transaction(0x40, {}, {});
    i2c.missing_address = mux_type::default_address;

    // Exercise
    expect(throws<hal::no_such_device>(
      [&] { static_cast<void>(mux.get_ports_status()); }));
    i2c.missing_address.reset();
    bus.transaction(0x40, {}, {});

    // Verify
    expect(fatal(that % 5U == i2c.calls.size()));
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[3].written);
  };

  "downstream errors propagate while the selection remains reusable"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c);
    adapter bus(mux, 0x01);
    i2c.missing_address = 0x40;

    // Exercise
    expect(throws<hal::no_such_device>([&] { bus.transaction(0x40, {}, {}); }));
    i2c.missing_address.reset();
    bus.transaction(0x40, {}, {});

    // Verify
    expect(fatal(that % 3U == i2c.calls.size()));
    expect(that % 0x40 == i2c.calls[2].address);
  };
}
}  // namespace

int main()
{
  constructor_test();
  set_ports_test();
  get_ports_status_test();
  i2c_adapter_test();
}
