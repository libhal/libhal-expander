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
import hal.util;
import scatter_span;

import :tca9548a;

namespace hal::expander {
namespace {
constexpr hal::byte first_address = 0b111'0000;
constexpr hal::byte last_address = 0b111'0111;
}  // namespace

tca9548a::tca9548a(hal::ref<hal::i2c> p_i2c, hal::byte p_address)
  : m_i2c(p_i2c)
  , m_address(p_address)
{
  if ((p_address < first_address) or (p_address > last_address)) {
    throw hal::argument_out_of_domain(this);
  }
}

void tca9548a::set_ports(std::bitset<8> p_ports)
{
  std::array const control{ static_cast<hal::byte>(p_ports.to_ulong()) };
  // A failed write may still have changed the hardware selection.
  m_selected_ports = 0;
  hal::write(*m_i2c, m_address, { control });
  m_selected_ports = control[0];
}

std::bitset<8> tca9548a::get_ports_status()
{
  m_selected_ports = 0;
  auto const ports = hal::read<1>(*m_i2c, m_address)[0];
  m_selected_ports = ports;
  return { ports };
}

tca9548a::channel::channel(hal::ref<tca9548a> p_mux, std::bitset<8> p_ports)
  : m_mux(p_mux)
  , m_ports(static_cast<hal::byte>(p_ports.to_ulong()))
{
  if (m_ports == 0) {
    throw hal::argument_out_of_domain(this);
  }
  if ((m_mux->m_acquired_ports & m_ports) != 0) {
    throw hal::device_or_resource_busy(this);
  }
  m_mux->m_acquired_ports |= m_ports;
}

tca9548a::channel::~channel()
{
  m_mux->m_acquired_ports &= static_cast<hal::byte>(~m_ports);
}

void tca9548a::channel::driver_transaction(
  hal::byte p_address,
  mem::scatter_span<hal::byte const> p_data_out,
  mem::scatter_span<hal::byte> p_data_in)
{
  if (m_mux->m_selected_ports != m_ports) {
    m_mux->set_ports(m_ports);
  }
  m_mux->m_i2c->transaction(p_address, p_data_out, p_data_in);
}
}  // namespace hal::expander
