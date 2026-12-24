#include "nes_cpu.h"
#include "nes_ppu.h"
#include "nes_apu.h"



#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

NESCPU::NESCPU() {
	memory.resize(65536);
	memory.fill(0);
}

NESCPU::~NESCPU() {}

void NESCPU::_bind_methods() {
   ClassDB::bind_method(D_METHOD("save_battery_ram"), &NESCPU::save_battery_ram);

	ClassDB::bind_method(D_METHOD("_on_ppu_nmi_requested"), &NESCPU::_on_ppu_nmi_requested);
	ClassDB::bind_method(D_METHOD("read_byte", "address"), &NESCPU::read_byte);
	ClassDB::bind_method(D_METHOD("write_byte", "address", "value"), &NESCPU::write_byte);
	ClassDB::bind_method(D_METHOD("cpu_step"), &NESCPU::cpu_step);
	ClassDB::bind_method(D_METHOD("reset"), &NESCPU::reset);
	ClassDB::bind_method(D_METHOD("load_program", "program", "start_address"), &NESCPU::load_program, DEFVAL(0x8000));
	ClassDB::bind_method(D_METHOD("load_ines_rom", "path"), &NESCPU::load_ines_rom);

	ClassDB::bind_method(D_METHOD("set_suppress_unknown_opcode_warnings", "value"), &NESCPU::set_suppress_unknown_opcode_warnings);
	ClassDB::bind_method(D_METHOD("get_suppress_unknown_opcode_warnings"), &NESCPU::get_suppress_unknown_opcode_warnings);
	ClassDB::bind_method(D_METHOD("set_a", "value"), &NESCPU::set_a);
	ClassDB::bind_method(D_METHOD("get_a"), &NESCPU::get_a);
	ClassDB::bind_method(D_METHOD("set_x", "value"), &NESCPU::set_x);
	ClassDB::bind_method(D_METHOD("get_x"), &NESCPU::get_x);
	ClassDB::bind_method(D_METHOD("set_y", "value"), &NESCPU::set_y);
	ClassDB::bind_method(D_METHOD("get_y"), &NESCPU::get_y);
	ClassDB::bind_method(D_METHOD("set_pc", "value"), &NESCPU::set_pc);
	ClassDB::bind_method(D_METHOD("get_pc"), &NESCPU::get_pc);
	ClassDB::bind_method(D_METHOD("set_sp", "value"), &NESCPU::set_sp);
	ClassDB::bind_method(D_METHOD("get_sp"), &NESCPU::get_sp);
	ClassDB::bind_method(D_METHOD("get_cycles"), &NESCPU::get_cycles);
	ClassDB::bind_method(D_METHOD("get_rom_loaded"), &NESCPU::get_rom_loaded);
	ClassDB::bind_method(D_METHOD("get_nmi_pending"), &NESCPU::get_nmi_pending);
   ClassDB::bind_method(D_METHOD("set_controller_buttons", "buttons"), &NESCPU::set_controller_buttons);
	ClassDB::bind_method(D_METHOD("save_quick_state"), &NESCPU::save_quick_state);
	ClassDB::bind_method(D_METHOD("load_quick_state"), &NESCPU::load_quick_state);
	ClassDB::bind_method(D_METHOD("save_state_slot", "slot"), &NESCPU::save_state_slot, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("load_state_slot", "slot"), &NESCPU::load_state_slot, DEFVAL(0));



   ClassDB::bind_method(D_METHOD("set_speed_scale", "value"), &NESCPU::set_speed_scale);
   ClassDB::bind_method(D_METHOD("get_speed_scale"), &NESCPU::get_speed_scale);
   ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed_scale"), "set_speed_scale", "get_speed_scale");


	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "suppress_unknown_opcode_warnings"), "set_suppress_unknown_opcode_warnings", "get_suppress_unknown_opcode_warnings");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "A"), "set_a", "get_a");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "X"), "set_x", "get_x");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "Y"), "set_y", "get_y");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "PC"), "set_pc", "get_pc");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "SP"), "set_sp", "get_sp");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "cycles"), "", "get_cycles");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "rom_loaded"), "", "get_rom_loaded");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "nmi_pending"), "", "get_nmi_pending");
}

void NESCPU::_ready() {
	if (memory.size() != 65536) {
		memory.resize(65536);
		memory.fill(0);
	}
	ppu = Object::cast_to<Node>(get_node_or_null(NodePath("PPU")));
	native_ppu = Object::cast_to<NESPPU>(ppu);
	if (ppu != nullptr && ppu->has_signal("nmi_requested")) {
		ppu->connect("nmi_requested", Callable(this, "_on_ppu_nmi_requested"));
	}
	apu = Object::cast_to<NESAPU>(get_node_or_null(NodePath("APU")));
}

void NESCPU::_process(double delta) {
   if (!rom_loaded || speed_scale <= 0.0) {
       return;
   }
   cycle_accumulator += delta * CPU_FREQUENCY * speed_scale;
   
	int instruction_count = 0;
	while (cycle_accumulator > 0.0) {
		if (instruction_count >= MAX_INSTRUCTIONS_PER_FRAME * std::max(1.0, speed_scale)) {
			break;
		}
		if (dma_stall_cycles > 0) {
			int stall_cycles = dma_stall_cycles;
			int available = (int)std::ceil(cycle_accumulator);
			if (available < stall_cycles) {
				stall_cycles = available;
			}
			if (stall_cycles <= 0) {
				break;
			}
			dma_stall_cycles -= stall_cycles;
			cycles += stall_cycles;
			if (native_ppu != nullptr) {
				native_ppu->clock(stall_cycles * 3);
			}
			if (apu != nullptr) {
				apu->clock(stall_cycles);
			}
			cycle_accumulator -= (double)stall_cycles;
			continue;
		}
		int old_cycles = cycles;
		cpu_step();
		int elapsed_cycles = cycles - old_cycles;
		if (elapsed_cycles <= 0) {
			UtilityFunctions::push_error("CPU instruction did not advance the cycle counter.");
			rom_loaded = false;
			return;
		}
		if (native_ppu != nullptr) {
			native_ppu->clock(elapsed_cycles * 3);
		}
		if (apu != nullptr) {
			apu->clock(elapsed_cycles);
		}
		cycle_accumulator -= (double)elapsed_cycles;
		instruction_count += 1;
	}
}


int NESCPU::read_byte(int address) {
	address &= 0xFFFF;
	if (address == 0x4015) {
		return apu != nullptr ? apu->cpu_read_status() : 0;
	}
	if (address == 0x4016) {
		return read_controller();
	}
	if (address == 0x4017) {
		return read_controller2();
	}

	if (address >= 0x2000 && address <= 0x3FFF) {
		int register_address = 0x2000 + ((address - 0x2000) % 8);
		if (ppu == nullptr) {
			return 0;
		}
		return (int)ppu->call("cpu_read_register", register_address);
	}
	uint8_t mapped = 0;
	if (mapper != nullptr && mapper->cpu_read(address, mapped)) {
		return mapped;
	}
	if (address < 0x2000) {
		return memory[address & 0x07FF];
	}
	return memory[address];
}

void NESCPU::write_byte(int address, int value) {
	address &= 0xFFFF;
	value &= 0xFF;
	if (address == 0x4016) {
		write_controller(value);
		return;
	}
	if (address == 0x4014) {
		perform_oam_dma(value);
		return;
	}
	if ((address >= 0x4000 && address <= 0x4013) || address == 0x4015 || address == 0x4017) {
		if (apu != nullptr) {
			apu->cpu_write_register(address, value);
		}
		return;
	}
	if (address >= 0x2000 && address <= 0x3FFF) {
		int register_address = 0x2000 + ((address - 0x2000) % 8);
		if (ppu != nullptr) {
			ppu->call("cpu_write_register", register_address, value);
		}
		return;
	}
	if (mapper != nullptr && mapper->cpu_write(address, static_cast<uint8_t>(value))) {
   	return;
	}
	if (address < 0x2000) {
		memory.set(address & 0x07FF, value);
		return;
	}
	memory.set(address, value);
}

void NESCPU::_on_ppu_nmi_requested() {
	nmi_pending = true;
}

int NESCPU::fetch_byte() {
	int value = read_byte(pc);
	pc = (pc + 1) & 0xFFFF;
	return value;
}

int NESCPU::fetch_word() {
	int low = fetch_byte();
	int high = fetch_byte();
	return low | (high << 8);
}

void NESCPU::int_flags(int value) {
	value &= 0xFF;
	z_flag = value == 0;
	n_flag = (value & 0x80) != 0;
}

int NESCPU::set_nz(int value) {
	value &= 0xFF;
	int_flags(value);
	return value;
}

void NESCPU::push_byte(int value) {
	write_byte(0x100 | sp, value);
	sp = (sp - 1) & 0xFF;
}

int NESCPU::pop_byte() {
	sp = (sp + 1) & 0xFF;
	return read_byte(0x100 | sp);
}

void NESCPU::push_word(int value) {
	push_byte((value >> 8) & 0xFF);
	push_byte(value & 0xFF);
}

int NESCPU::pop_word() {
	int low = pop_byte();
	int high = pop_byte();
	return low | (high << 8);
}

int NESCPU::get_status() const {
	int status = 0x20;
	if (c_flag) {
		status |= 0x01;
	}
	if (z_flag) {
		status |= 0x02;
	}
	if (i_flag) {
		status |= 0x04;
	}
	if (d_flag) {
		status |= 0x08;
	}
	if (v_flag) {
		status |= 0x40;
	}
	if (n_flag) {
		status |= 0x80;
	}
	return status;
}

void NESCPU::set_status(int value) {
	c_flag = (value & 0x01) != 0;
	z_flag = (value & 0x02) != 0;
	i_flag = (value & 0x04) != 0;
	d_flag = (value & 0x08) != 0;
	v_flag = (value & 0x40) != 0;
	n_flag = (value & 0x80) != 0;
}

void NESCPU::reset() {
	nmi_pending = false;
	a = 0;
	x = 0;
	y = 0;
	sp = 0xFD;
	c_flag = false;
	z_flag = false;
	i_flag = true;
	d_flag = false;
	v_flag = false;
	n_flag = false;
	cycles = 0;
	pc = read_byte(0xFFFC) | (read_byte(0xFFFD) << 8);
}

void NESCPU::load_program(const PackedByteArray &program, int start_address) {
	for (int64_t i = 0; i < program.size(); i++) {
		write_byte(start_address + (int)i, program[i]);
	}
	write_byte(0xFFFC, start_address & 0xFF);
	write_byte(0xFFFD, (start_address >> 8) & 0xFF);
	reset();
}

void NESCPU::branch(bool condition) {
	int offset = fetch_byte();
	if (condition) {
		if (offset >= 0x80) {
			offset -= 0x100;
		}
		int old_pc = pc;
		pc = (pc + offset) & 0xFFFF;
		cycles += 1;
		if ((old_pc & 0xFF00) != (pc & 0xFF00)) {
			cycles += 1;
		}
	}
}

void NESCPU::compare_register(int reg, int value) {
	int result = reg - value;
	c_flag = reg >= value;
	z_flag = (result & 0xFF) == 0;
	n_flag = (result & 0x80) != 0;
}

void NESCPU::adc(int value) {
	value &= 0xFF;
	int result = a + value + (c_flag ? 1 : 0);
	v_flag = ((~(a ^ value) & (a ^ result) & 0x80) != 0);
	c_flag = result > 0xFF;
	a = set_nz(result);
}

void NESCPU::sbc(int value) {
	value &= 0xFF;
	int result = a + (value ^ 0xFF) + (c_flag ? 1 : 0);
	v_flag = (((a ^ result) & (a ^ value) & 0x80) != 0);
	c_flag = result > 0xFF;
	a = set_nz(result);
}

int NESCPU::read_zero_page() {
	return read_byte(fetch_byte());
}

int NESCPU::read_zero_page_x() {
	return read_byte((fetch_byte() + x) & 0xFF);
}

int NESCPU::read_zero_page_y() {
	return read_byte((fetch_byte() + y) & 0xFF);
}

int NESCPU::read_absolute() {
	return read_byte(fetch_word());
}

int NESCPU::read_absolute_x() {
	int address = fetch_word();
	int final_address = (address + x) & 0xFFFF;
	if ((address & 0xFF00) != (final_address & 0xFF00)) {
		cycles += 1;
	}
	return read_byte(final_address);
}

int NESCPU::read_absolute_y() {
	int address = fetch_word();
	int final_address = (address + y) & 0xFFFF;
	if ((address & 0xFF00) != (final_address & 0xFF00)) {
		cycles += 1;
	}
	return read_byte(final_address);
}

int NESCPU::indirect_x_address() {
	int pointer = (fetch_byte() + x) & 0xFF;
	int low = read_byte(pointer);
	int high = read_byte((pointer + 1) & 0xFF);
	return low | (high << 8);
}

int NESCPU::indirect_y_address() {
	int pointer = fetch_byte();
	int low = read_byte(pointer);
	int high = read_byte((pointer + 1) & 0xFF);
	int address = low | (high << 8);
	return (address + y) & 0xFFFF;
}

int NESCPU::read_indirect_x() {
	return read_byte(indirect_x_address());
}

int NESCPU::read_indirect_y() {
	int address = indirect_y_address();
	int base = (address - y) & 0xFFFF;
	if ((base & 0xFF00) != (address & 0xFF00)) {
		cycles += 1;
	}
	return read_byte(address);
}

int NESCPU::asl(int value) {
	c_flag = (value & 0x80) != 0;
	return set_nz(value << 1);
}

int NESCPU::lsr(int value) {
	c_flag = (value & 0x01) != 0;
	return set_nz(value >> 1);
}

int NESCPU::rol(int value) {
	int old_carry = c_flag ? 1 : 0;
	c_flag = (value & 0x80) != 0;
	return set_nz((value << 1) | old_carry);
}

int NESCPU::ror(int value) {
	int old_carry = c_flag ? 1 : 0;
	c_flag = (value & 0x01) != 0;
	return set_nz((value >> 1) | (old_carry << 7));
}

void NESCPU::set_controller_buttons(int buttons) {
	controller_buttons = buttons & 0xFFFF;
}

void NESCPU::latch_controller() {
	controller_shift_register = controller_buttons & 0xFF;
	controller2_shift_register = (controller_buttons >> 8) & 0xFF;
}

int NESCPU::read_controller() {
	int result = 0;
	if (controller_strobe) {
		latch_controller();
		result = controller_buttons & 1;
	} else {
		result = controller_shift_register & 1;
		controller_shift_register = (controller_shift_register >> 1) | 0x80;
	}
	return 0x40 | result;
}

int NESCPU::read_controller2() {
	int result = 0;
	if (controller_strobe) {
		latch_controller();
		result = (controller_buttons >> 8) & 1;
	} else {
		result = controller2_shift_register & 1;
		controller2_shift_register = (controller2_shift_register >> 1) | 0x80;
	}
	return 0x40 | result;
}


void NESCPU::write_controller(int value) {
	bool new_strobe = (value & 1) != 0;
	if (controller_strobe && !new_strobe) {
		latch_controller();
	}
	controller_strobe = new_strobe;
	if (controller_strobe) {
		latch_controller();
	}
}

void NESCPU::perform_oam_dma(int page) {
	if (native_ppu == nullptr) {
		dma_stall_cycles += 513 + (cycles & 1);
		return;
	}
	int source_address = (page & 0xFF) << 8;
	int destination = (int)native_ppu->get("oam_address");
	PackedByteArray oam = native_ppu->get("oam");
	if (oam.size() < 256) {
		oam.resize(256);
	}
	for (int i = 0; i < 256; i++) {
		int value = read_byte(source_address + i);
		oam.set((destination + i) & 0xFF, value);
	}
	native_ppu->set("oam", oam);
	native_ppu->set("oam_address", (destination + 256) & 0xFF);
	dma_stall_cycles += 513 + (cycles & 1);
}

void NESCPU::cpu_step() {
	if (nmi_pending) {
		nmi_pending = false;
		push_word(pc);
		push_byte(get_status() & 0xEF);
		i_flag = true;
		pc = read_byte(0xFFFA) | (read_byte(0xFFFB) << 8);
		cycles += 7;
		return;
	}
   if (mapper != nullptr && mapper->irq_pending() && !i_flag) {
      mapper->clear_irq();
      push_word(pc);
      push_byte(get_status() & 0xEF);
      i_flag = true;
      pc = read_byte(0xFFFE) | (read_byte(0xFFFF) << 8);
      cycles += 7;
      return;
   }


	int opcode = fetch_byte();
	last_opcode_supported = true;
	switch (opcode) {
		case 0xA9:
			a = set_nz(fetch_byte());
			cycles += 2;
			break;
		case 0xA5:
			a = set_nz(read_byte(fetch_byte()));
			cycles += 3;
			break;
		case 0xAD:
			a = set_nz(read_byte(fetch_word()));
			cycles += 4;
			break;
		case 0xA2:
			x = set_nz(fetch_byte());
			cycles += 2;
			break;
		case 0xA0:
			y = set_nz(fetch_byte());
			cycles += 2;
			break;
		case 0x85:
			write_byte(fetch_byte(), a);
			cycles += 3;
			break;
		case 0x8D:
			write_byte(fetch_word(), a);
			cycles += 4;
			break;
		case 0x86:
			write_byte(fetch_byte(), x);
			cycles += 3;
			break;
		case 0x84:
			write_byte(fetch_byte(), y);
			cycles += 3;
			break;
		case 0xAA:
			x = set_nz(a);
			cycles += 2;
			break;
		case 0xA8:
			y = set_nz(a);
			cycles += 2;
			break;
		case 0x8A:
			a = set_nz(x);
			cycles += 2;
			break;
		case 0x98:
			a = set_nz(y);
			cycles += 2;
			break;
		case 0xBA:
			x = set_nz(sp);
			cycles += 2;
			break;
		case 0x9A:
			sp = x;
			cycles += 2;
			break;
		case 0xE8:
			x = set_nz(x + 1);
			cycles += 2;
			break;
		case 0xC8:
			y = set_nz(y + 1);
			cycles += 2;
			break;
		case 0xCA:
			x = set_nz(x - 1);
			cycles += 2;
			break;
		case 0x88:
			y = set_nz(y - 1);
			cycles += 2;
			break;
		case 0x69:
			adc(fetch_byte());
			cycles += 2;
			break;
		case 0xE9:
		case 0xEB:
			sbc(fetch_byte());
			cycles += 2;
			break;
		case 0x29:
			a = set_nz(a & fetch_byte());
			cycles += 2;
			break;
		case 0x09:
			a = set_nz(a | fetch_byte());
			cycles += 2;
			break;
		case 0x49:
			a = set_nz(a ^ fetch_byte());
			cycles += 2;
			break;
		case 0xC9:
			compare_register(a, fetch_byte());
			cycles += 2;
			break;
		case 0xE0:
			compare_register(x, fetch_byte());
			cycles += 2;
			break;
		case 0xC0:
			compare_register(y, fetch_byte());
			cycles += 2;
			break;
		case 0x4C:
			pc = fetch_word();
			cycles += 3;
			break;
		case 0x20: {
			int target = fetch_word();
			push_word(pc - 1);
			pc = target;
			cycles += 6;
			break;
		}
		case 0x60:
			pc = (pop_word() + 1) & 0xFFFF;
			cycles += 6;
			break;
		case 0x48:
			push_byte(a);
			cycles += 3;
			break;
		case 0x68:
			a = set_nz(pop_byte());
			cycles += 4;
			break;
		case 0x08:
			push_byte(get_status() | 0x30);
			cycles += 3;
			break;
		case 0x28:
			set_status(pop_byte());
			cycles += 4;
			break;
		case 0x18:
			c_flag = false;
			cycles += 2;
			break;
		case 0x38:
			c_flag = true;
			cycles += 2;
			break;
		case 0x58:
			i_flag = false;
			cycles += 2;
			break;
		case 0x78:
			i_flag = true;
			cycles += 2;
			break;
		case 0xB8:
			v_flag = false;
			cycles += 2;
			break;
		case 0xD8:
			d_flag = false;
			cycles += 2;
			break;
		case 0xF8:
			d_flag = true;
			cycles += 2;
			break;
		case 0xF0:
			branch(z_flag);
			cycles += 2;
			break;
		case 0xD0:
			branch(!z_flag);
			cycles += 2;
			break;
		case 0x10:
			branch(!n_flag);
			cycles += 2;
			break;
		case 0x30:
			branch(n_flag);
			cycles += 2;
			break;
		case 0x90:
			branch(!c_flag);
			cycles += 2;
			break;
		case 0xB0:
			branch(c_flag);
			cycles += 2;
			break;
		case 0x50:
			branch(!v_flag);
			cycles += 2;
			break;
		case 0x70:
			branch(v_flag);
			cycles += 2;
			break;
		case 0xEA:
			cycles += 2;
			break;
		case 0x01:
			a = set_nz(a | read_indirect_x());
			cycles += 6;
			break;
		case 0x05:
			a = set_nz(a | read_zero_page());
			cycles += 3;
			break;
		case 0x0D:
			a = set_nz(a | read_absolute());
			cycles += 4;
			break;
		case 0x11:
			a = set_nz(a | read_indirect_y());
			cycles += 5;
			break;
		case 0x15:
			a = set_nz(a | read_zero_page_x());
			cycles += 4;
			break;
		case 0x19:
			a = set_nz(a | read_absolute_y());
			cycles += 4;
			break;
		case 0x1D:
			a = set_nz(a | read_absolute_x());
			cycles += 4;
			break;
		case 0x21:
			a = set_nz(a & read_indirect_x());
			cycles += 6;
			break;
		case 0x25:
			a = set_nz(a & read_zero_page());
			cycles += 3;
			break;
		case 0x2D:
			a = set_nz(a & read_absolute());
			cycles += 4;
			break;
		case 0x31:
			a = set_nz(a & read_indirect_y());
			cycles += 5;
			break;
		case 0x35:
			a = set_nz(a & read_zero_page_x());
			cycles += 4;
			break;
		case 0x39:
			a = set_nz(a & read_absolute_y());
			cycles += 4;
			break;
		case 0x3D:
			a = set_nz(a & read_absolute_x());
			cycles += 4;
			break;
		case 0x41:
			a = set_nz(a ^ read_indirect_x());
			cycles += 6;
			break;
		case 0x45:
			a = set_nz(a ^ read_zero_page());
			cycles += 3;
			break;
		case 0x4D:
			a = set_nz(a ^ read_absolute());
			cycles += 4;
			break;
		case 0x51:
			a = set_nz(a ^ read_indirect_y());
			cycles += 5;
			break;
		case 0x55:
			a = set_nz(a ^ read_zero_page_x());
			cycles += 4;
			break;
		case 0x59:
			a = set_nz(a ^ read_absolute_y());
			cycles += 4;
			break;
		case 0x5D:
			a = set_nz(a ^ read_absolute_x());
			cycles += 4;
			break;
		case 0x61:
			adc(read_indirect_x());
			cycles += 6;
			break;
		case 0x65:
			adc(read_zero_page());
			cycles += 3;
			break;
		case 0x6D:
			adc(read_absolute());
			cycles += 4;
			break;
		case 0x71:
			adc(read_indirect_y());
			cycles += 5;
			break;
		case 0x75:
			adc(read_zero_page_x());
			cycles += 4;
			break;
		case 0x79:
			adc(read_absolute_y());
			cycles += 4;
			break;
		case 0x7D:
			adc(read_absolute_x());
			cycles += 4;
			break;
		case 0xC1:
			compare_register(a, read_indirect_x());
			cycles += 6;
			break;
		case 0xC5:
			compare_register(a, read_zero_page());
			cycles += 3;
			break;
		case 0xCD:
			compare_register(a, read_absolute());
			cycles += 4;
			break;
		case 0xD1:
			compare_register(a, read_indirect_y());
			cycles += 5;
			break;
		case 0xD5:
			compare_register(a, read_zero_page_x());
			cycles += 4;
			break;
		case 0xD9:
			compare_register(a, read_absolute_y());
			cycles += 4;
			break;
		case 0xDD:
			compare_register(a, read_absolute_x());
			cycles += 4;
			break;
		case 0xE1:
			sbc(read_indirect_x());
			cycles += 6;
			break;
		case 0xE5:
			sbc(read_zero_page());
			cycles += 3;
			break;
		case 0xED:
			sbc(read_absolute());
			cycles += 4;
			break;
		case 0xF1:
			sbc(read_indirect_y());
			cycles += 5;
			break;
		case 0xF5:
			sbc(read_zero_page_x());
			cycles += 4;
			break;
		case 0xF9:
			sbc(read_absolute_y());
			cycles += 4;
			break;
		case 0xFD:
			sbc(read_absolute_x());
			cycles += 4;
			break;
		case 0xE4:
			compare_register(x, read_zero_page());
			cycles += 3;
			break;
		case 0xEC:
			compare_register(x, read_absolute());
			cycles += 4;
			break;
		case 0xC4:
			compare_register(y, read_zero_page());
			cycles += 3;
			break;
		case 0xCC:
			compare_register(y, read_absolute());
			cycles += 4;
			break;
		case 0x24: {
			int bit_value = read_zero_page();
			z_flag = (a & bit_value) == 0;
			n_flag = (bit_value & 0x80) != 0;
			v_flag = (bit_value & 0x40) != 0;
			cycles += 3;
			break;
		}
		case 0x2C: {
			int bit_value_abs = read_absolute();
			z_flag = (a & bit_value_abs) == 0;
			n_flag = (bit_value_abs & 0x80) != 0;
			v_flag = (bit_value_abs & 0x40) != 0;
			cycles += 4;
			break;
		}
		case 0x0A:
			a = asl(a);
			cycles += 2;
			break;
		case 0x06: {
			int asl_zp = fetch_byte();
			write_byte(asl_zp, asl(read_byte(asl_zp)));
			cycles += 5;
			break;
		}
		case 0x0E: {
			int asl_abs = fetch_word();
			write_byte(asl_abs, asl(read_byte(asl_abs)));
			cycles += 6;
			break;
		}
		case 0x16: {
			int asl_zpx = (fetch_byte() + x) & 0xFF;
			write_byte(asl_zpx, asl(read_byte(asl_zpx)));
			cycles += 6;
			break;
		}
		case 0x1E: {
			int asl_absx = (fetch_word() + x) & 0xFFFF;
			write_byte(asl_absx, asl(read_byte(asl_absx)));
			cycles += 7;
			break;
		}
		case 0x4A:
			a = lsr(a);
			cycles += 2;
			break;
		case 0x46: {
			int lsr_zp = fetch_byte();
			write_byte(lsr_zp, lsr(read_byte(lsr_zp)));
			cycles += 5;
			break;
		}
		case 0x4E: {
			int lsr_abs = fetch_word();
			write_byte(lsr_abs, lsr(read_byte(lsr_abs)));
			cycles += 6;
			break;
		}
		case 0x56: {
			int lsr_zpx = (fetch_byte() + x) & 0xFF;
			write_byte(lsr_zpx, lsr(read_byte(lsr_zpx)));
			cycles += 6;
			break;
		}
		case 0x5E: {
			int lsr_absx = (fetch_word() + x) & 0xFFFF;
			write_byte(lsr_absx, lsr(read_byte(lsr_absx)));
			cycles += 7;
			break;
		}
		case 0x2A:
			a = rol(a);
			cycles += 2;
			break;
		case 0x26: {
			int rol_zp = fetch_byte();
			write_byte(rol_zp, rol(read_byte(rol_zp)));
			cycles += 5;
			break;
		}
		case 0x2E: {
			int rol_abs = fetch_word();
			write_byte(rol_abs, rol(read_byte(rol_abs)));
			cycles += 6;
			break;
		}
		case 0x36: {
			int rol_zpx = (fetch_byte() + x) & 0xFF;
			write_byte(rol_zpx, rol(read_byte(rol_zpx)));
			cycles += 6;
			break;
		}
		case 0x3E: {
			int rol_absx = (fetch_word() + x) & 0xFFFF;
			write_byte(rol_absx, rol(read_byte(rol_absx)));
			cycles += 7;
			break;
		}
		case 0x6A:
			a = ror(a);
			cycles += 2;
			break;
		case 0x66: {
			int ror_zp = fetch_byte();
			write_byte(ror_zp, ror(read_byte(ror_zp)));
			cycles += 5;
			break;
		}
		case 0x6E: {
			int ror_abs = fetch_word();
			write_byte(ror_abs, ror(read_byte(ror_abs)));
			cycles += 6;
			break;
		}
		case 0x76: {
			int ror_zpx = (fetch_byte() + x) & 0xFF;
			write_byte(ror_zpx, ror(read_byte(ror_zpx)));
			cycles += 6;
			break;
		}
		case 0x7E: {
			int ror_absx = (fetch_word() + x) & 0xFFFF;
			write_byte(ror_absx, ror(read_byte(ror_absx)));
			cycles += 7;
			break;
		}
		case 0x81:
			write_byte(indirect_x_address(), a);
			cycles += 6;
			break;
		case 0x91:
			write_byte(indirect_y_address(), a);
			cycles += 6;
			break;
		case 0x95: {
			int sta_zpx = (fetch_byte() + x) & 0xFF;
			write_byte(sta_zpx, a);
			cycles += 4;
			break;
		}
		case 0x99: {
			int sta_absy = (fetch_word() + y) & 0xFFFF;
			write_byte(sta_absy, a);
			cycles += 5;
			break;
		}
		case 0x9D: {
			int sta_absx = (fetch_word() + x) & 0xFFFF;
			write_byte(sta_absx, a);
			cycles += 5;
			break;
		}
		case 0x8E:
			write_byte(fetch_word(), x);
			cycles += 4;
			break;
		case 0x96: {
			int stx_zpy = (fetch_byte() + y) & 0xFF;
			write_byte(stx_zpy, x);
			cycles += 4;
			break;
		}
		case 0x8C:
			write_byte(fetch_word(), y);
			cycles += 4;
			break;
		case 0x94: {
			int sty_zpx = (fetch_byte() + x) & 0xFF;
			write_byte(sty_zpx, y);
			cycles += 4;
			break;
		}
		case 0xA1:
			a = set_nz(read_indirect_x());
			cycles += 6;
			break;
		case 0xB1:
			a = set_nz(read_indirect_y());
			cycles += 5;
			break;
		case 0xB5:
			a = set_nz(read_zero_page_x());
			cycles += 4;
			break;
		case 0xB9:
			a = set_nz(read_absolute_y());
			cycles += 4;
			break;
		case 0xBD:
			a = set_nz(read_absolute_x());
			cycles += 4;
			break;
		case 0xA6:
			x = set_nz(read_zero_page());
			cycles += 3;
			break;
		case 0xAE:
			x = set_nz(read_absolute());
			cycles += 4;
			break;
		case 0xB6:
			x = set_nz(read_zero_page_y());
			cycles += 4;
			break;
		case 0xBE:
			x = set_nz(read_absolute_y());
			cycles += 4;
			break;
		case 0xA4:
			y = set_nz(read_zero_page());
			cycles += 3;
			break;
		case 0xAC:
			y = set_nz(read_absolute());
			cycles += 4;
			break;
		case 0xB4:
			y = set_nz(read_zero_page_x());
			cycles += 4;
			break;
		case 0xBC:
			y = set_nz(read_absolute_x());
			cycles += 4;
			break;
		case 0xC6: {
			int address = fetch_byte();
			write_byte(address, set_nz(read_byte(address) - 1));
			cycles += 5;
			break;
		}
		case 0xCE: {
			int address = fetch_word();
			write_byte(address, set_nz(read_byte(address) - 1));
			cycles += 6;
			break;
		}
		case 0xD6: {
			int address = (fetch_byte() + x) & 0xFF;
			write_byte(address, set_nz(read_byte(address) - 1));
			cycles += 6;
			break;
		}
		case 0xDE: {
			int address = (fetch_word() + x) & 0xFFFF;
			write_byte(address, set_nz(read_byte(address) - 1));
			cycles += 7;
			break;
		}
		case 0xE6: {
			int address = fetch_byte();
			write_byte(address, set_nz(read_byte(address) + 1));
			cycles += 5;
			break;
		}
		case 0xEE: {
			int address = fetch_word();
			write_byte(address, set_nz(read_byte(address) + 1));
			cycles += 6;
			break;
		}
		case 0xF6: {
			int address = (fetch_byte() + x) & 0xFF;
			write_byte(address, set_nz(read_byte(address) + 1));
			cycles += 6;
			break;
		}
		case 0xFE: {
			int address = (fetch_word() + x) & 0xFFFF;
			write_byte(address, set_nz(read_byte(address) + 1));
			cycles += 7;
			break;
		}
		case 0x00:
			pc = (pc + 1) & 0xFFFF;
			push_word(pc);
			push_byte(get_status() | 0x30);
			i_flag = true;
			pc = read_byte(0xFFFE) | (read_byte(0xFFFF) << 8);
			cycles += 7;
			break;
		case 0x40:
			set_status(pop_byte() & 0xEF);
			pc = pop_word();
			cycles += 6;
			break;
		case 0x6C: {
			int pointer = fetch_word();
			int low = read_byte(pointer);
			int high_address = (pointer & 0xFF00) | ((pointer + 1) & 0x00FF);
			int high = read_byte(high_address);
			pc = low | (high << 8);
			cycles += 5;
			break;
		}
		default:
			last_opcode_supported = false;
			if (!suppress_unknown_opcode_warnings) {
				UtilityFunctions::push_warning(vformat(
						"Unknown or unimplemented opcode $%02X at $%04X",
						opcode,
						(pc - 1) & 0xFFFF));
			}
			break;
	}
	debug_instruction_count += 1;
}

bool NESCPU::load_ines_rom(const String &path) {
   save_battery_ram();
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
	if (file.is_null()) {
		UtilityFunctions::push_error("Could not open ROM: " + path);
		return false;
	}
	PackedByteArray data = file->get_buffer(file->get_length());
	file->close();
	if (data.size() < 16) {
		UtilityFunctions::push_error("ROM is too small to contain an iNES header.");
		return false;
	}
	if (data[0] != 0x4E || data[1] != 0x45 || data[2] != 0x53 || data[3] != 0x1A) {
		UtilityFunctions::push_error("Invalid iNES header.");
		return false;
	}
	int prg_banks = data[4];
	int chr_banks = data[5];
	int flags6 = data[6];
   has_battery = (flags6 & 0x02) != 0;
   current_rom_path = path;

   int mirroring = flags6 & 1;
   bool four_screen = (flags6 & 0x08) != 0;
   
   if (has_node(NodePath("PPU"))) {
       Node *ppu_node = get_node<Node>(NodePath("PPU"));
       ppu_node->call("set_mirroring", mirroring);
       ppu_node->call("set_four_screen", four_screen);
   }
	int flags7 = data[7];
	int mapper_id = (flags6 >> 4) | (flags7 & 0xF0);

	int prg_size = prg_banks * 16384;
	int chr_size = chr_banks * 8192;
	int offset = 16;
	if ((flags6 & 0x04) != 0) {
		offset += 512;
	}
	if (data.size() < offset + prg_size + chr_size) {
		UtilityFunctions::push_error("ROM data is incomplete.");
		return false;
	}

	std::vector<uint8_t> prg_vec(prg_size);
	for (int i = 0; i < prg_size; i++) {
		prg_vec[i] = data[offset + i];
	}
	offset += prg_size;

	std::vector<uint8_t> chr_vec(chr_size);
	for (int i = 0; i < chr_size; i++) {
		chr_vec[i] = data[offset + i];
	}

	mapper = create_mapper(mapper_id, std::move(prg_vec), std::move(chr_vec), prg_banks, chr_banks);
	if (mapper == nullptr) {
		UtilityFunctions::push_error("Unsupported mapper: " + String::num_int64(mapper_id));
		return false;
	}
   load_battery_ram();

	memory.fill(0);

	NESPPU *native_ppu = Object::cast_to<NESPPU>(get_node_or_null(NodePath("PPU")));
	if (native_ppu != nullptr) {
		native_ppu->set_mirroring(mirroring);
		native_ppu->set_four_screen(four_screen);
		native_ppu->set_mapper(mapper.get());
	}

	reset();
	UtilityFunctions::print("Loaded ROM: ", path.get_file());
	UtilityFunctions::print("Mapper: ", mapper_id);
	UtilityFunctions::print("PRG size: ", prg_size, " bytes");
	UtilityFunctions::print("CHR size: ", chr_size, " bytes");
	UtilityFunctions::print(vformat("Reset address: $%04X", pc));
	UtilityFunctions::print("Mirroring: ", mirroring);
	cycle_accumulator = 0.0;
	rom_loaded = true;
	return true;

}

void NESCPU::set_suppress_unknown_opcode_warnings(bool value) { suppress_unknown_opcode_warnings = value; }
bool NESCPU::get_suppress_unknown_opcode_warnings() const { return suppress_unknown_opcode_warnings; }
int NESCPU::get_a() const { return a; }
void NESCPU::set_a(int value) { a = value & 0xFF; }
int NESCPU::get_x() const { return x; }
void NESCPU::set_x(int value) { x = value & 0xFF; }
int NESCPU::get_y() const { return y; }
void NESCPU::set_y(int value) { y = value & 0xFF; }
int NESCPU::get_pc() const { return pc; }
void NESCPU::set_pc(int value) { pc = value & 0xFFFF; }
int NESCPU::get_sp() const { return sp; }
void NESCPU::set_sp(int value) { sp = value & 0xFF; }
int NESCPU::get_cycles() const { return cycles; }
bool NESCPU::get_rom_loaded() const { return rom_loaded; }
bool NESCPU::get_nmi_pending() const { return nmi_pending; }
void NESCPU::set_speed_scale(double value) {
    speed_scale = std::max(0.0, value);
    if (apu != nullptr) {
        apu->set_speed_scale(speed_scale);
    }
}

double NESCPU::get_speed_scale() const { return speed_scale; }



void NESCPU::save_battery_ram() {
	if (!has_battery || mapper == nullptr || current_rom_path.is_empty()) {
		return;
	}
	const std::vector<uint8_t> *ram = mapper->get_prg_ram();
	if (ram == nullptr || ram->empty()) {
		return;
	}

	String sav_path = current_rom_path.get_basename() + ".sav";
	Ref<FileAccess> file = FileAccess::open(sav_path, FileAccess::WRITE);
	if (file.is_null()) {
		UtilityFunctions::push_error("Failed to write save file: " + sav_path);
		return;
	}

	PackedByteArray buf;
	buf.resize(ram->size());
	for (size_t i = 0; i < ram->size(); ++i) {
		buf.set(i, (*ram)[i]);
	}
	file->store_buffer(buf);
	file->close();
	UtilityFunctions::print("Saved battery RAM to: ", sav_path.get_file());
}

void NESCPU::load_battery_ram() {
	if (!has_battery || mapper == nullptr || current_rom_path.is_empty()) {
		return;
	}
	String sav_path = current_rom_path.get_basename() + ".sav";
	if (!FileAccess::file_exists(sav_path)) {
		return;
	}

	Ref<FileAccess> file = FileAccess::open(sav_path, FileAccess::READ);
	if (file.is_null()) {
		return;
	}

	PackedByteArray buf = file->get_buffer(file->get_length());
	file->close();

	std::vector<uint8_t> ram(buf.size());
	for (int i = 0; i < buf.size(); ++i) {
		ram[i] = buf[i];
	}
	mapper->load_prg_ram(ram);
	UtilityFunctions::print("Loaded battery RAM from: ", sav_path.get_file());
}

void NESCPU::_exit_tree() {
	save_battery_ram();
}


NESCPU::SaveState NESCPU::capture_state() const {
	SaveState s;
	s.valid = true;

	// CPU
	s.a = a; s.x = x; s.y = y; s.pc = pc; s.sp = sp;
	s.nmi_pending = nmi_pending;
	s.c_flag = c_flag; s.z_flag = z_flag; s.i_flag = i_flag;
	s.d_flag = d_flag; s.v_flag = v_flag; s.n_flag = n_flag;
	s.cycles = cycles;
	s.dma_stall_cycles = dma_stall_cycles;
	s.memory = memory;

	// PPU
	if (native_ppu != nullptr) {
		s.ppu_control = native_ppu->get_control();
		s.ppu_mask = native_ppu->get_mask();
		s.ppu_status = native_ppu->get_status();
		s.ppu_oam_address = native_ppu->get_oam_address();
		s.ppu_vram_address = native_ppu->get_vram_address();
		s.ppu_temporary_address = native_ppu->get_temporary_address();
		s.ppu_fine_x = native_ppu->get_fine_x();
		s.ppu_scroll_x = native_ppu->get_scroll_x();
		s.ppu_scroll_y = native_ppu->get_scroll_y();
		s.ppu_read_buffer = native_ppu->get_read_buffer();
		s.ppu_open_bus = native_ppu->get_open_bus();
		s.ppu_dot = native_ppu->get_dot();
		s.ppu_scanline = native_ppu->get_scanline();
		s.ppu_frame = native_ppu->get_frame();
		s.ppu_write_toggle = native_ppu->get_write_toggle();
		s.ppu_nametable_ram = native_ppu->get_nametable_ram();
		s.ppu_palette_ram = native_ppu->get_palette_ram();
		s.ppu_oam = native_ppu->get_oam();
	}

	// Mapper
	if (mapper != nullptr) {
		s.mapper_data = mapper->serialize_state();
	}

	return s;
}

void NESCPU::restore_state(const SaveState &s) {
	if (!s.valid) {
		return;
	}

	// CPU
	a = s.a; x = s.x; y = s.y; pc = s.pc; sp = s.sp;
	nmi_pending = s.nmi_pending;
	c_flag = s.c_flag; z_flag = s.z_flag; i_flag = s.i_flag;
	d_flag = s.d_flag; v_flag = s.v_flag; n_flag = s.n_flag;
	cycles = s.cycles;
	dma_stall_cycles = s.dma_stall_cycles;
	memory = s.memory;

	// PPU
	if (native_ppu != nullptr) {
		native_ppu->set_control(s.ppu_control);
		native_ppu->set_mask(s.ppu_mask);
		native_ppu->set_status(s.ppu_status);
		native_ppu->set_oam_address(s.ppu_oam_address);
		native_ppu->set_vram_address(s.ppu_vram_address);
		native_ppu->set_temporary_address(s.ppu_temporary_address);
		native_ppu->set_fine_x(s.ppu_fine_x);
		native_ppu->set_scroll_x(s.ppu_scroll_x);
		native_ppu->set_scroll_y(s.ppu_scroll_y);
		native_ppu->set_read_buffer(s.ppu_read_buffer);
		native_ppu->set_open_bus(s.ppu_open_bus);
		native_ppu->set_dot(s.ppu_dot);
		native_ppu->set_scanline(s.ppu_scanline);
		native_ppu->set_frame(s.ppu_frame);
		native_ppu->set_write_toggle(s.ppu_write_toggle);
		native_ppu->set_nametable_ram(s.ppu_nametable_ram);
		native_ppu->set_palette_ram(s.ppu_palette_ram);
		native_ppu->set_oam(s.ppu_oam);
	}

	// Mapper
	if (mapper != nullptr) {
		mapper->deserialize_state(s.mapper_data);
	}

	cycle_accumulator = 0.0;
}

void NESCPU::save_quick_state() {
	if (!rom_loaded) return;
	quick_state = capture_state();
	UtilityFunctions::print("Saved quick state!");
}

bool NESCPU::load_quick_state() {
	if (!rom_loaded || !quick_state.valid) return false;
	restore_state(quick_state);
	UtilityFunctions::print("Loaded quick state!");
	return true;
}

bool NESCPU::save_state_slot(int slot) {
	if (!rom_loaded || current_rom_path.is_empty()) {
		return false;
	}

	SaveState s = capture_state();
	String state_path = current_rom_path.get_basename() + vformat(".slot%d.state", slot);
	Ref<FileAccess> f = FileAccess::open(state_path, FileAccess::WRITE);
	if (f.is_null()) {
		UtilityFunctions::push_error("Failed to write save state: " + state_path);
		return false;
	}

	// Header magic
	f->store_32(0x53454E01); // "NES\x01"

	// CPU
	f->store_32(s.a); f->store_32(s.x); f->store_32(s.y);
	f->store_32(s.pc); f->store_32(s.sp);
	f->store_8(s.nmi_pending ? 1 : 0);
	f->store_8(s.c_flag ? 1 : 0); f->store_8(s.z_flag ? 1 : 0);
	f->store_8(s.i_flag ? 1 : 0); f->store_8(s.d_flag ? 1 : 0);
	f->store_8(s.v_flag ? 1 : 0); f->store_8(s.n_flag ? 1 : 0);
	f->store_32(s.cycles); f->store_32(s.dma_stall_cycles);
	f->store_32(s.memory.size());
	f->store_buffer(s.memory);

	// PPU
	f->store_32(s.ppu_control); f->store_32(s.ppu_mask);
	f->store_32(s.ppu_status); f->store_32(s.ppu_oam_address);
	f->store_32(s.ppu_vram_address); f->store_32(s.ppu_temporary_address);
	f->store_32(s.ppu_fine_x); f->store_32(s.ppu_scroll_x);
	f->store_32(s.ppu_scroll_y); f->store_32(s.ppu_read_buffer);
	f->store_32(s.ppu_open_bus); f->store_32(s.ppu_dot);
	f->store_32(s.ppu_scanline); f->store_32(s.ppu_frame);
	f->store_8(s.ppu_write_toggle ? 1 : 0);

	f->store_32(s.ppu_nametable_ram.size());
	f->store_buffer(s.ppu_nametable_ram);
	f->store_32(s.ppu_palette_ram.size());
	f->store_buffer(s.ppu_palette_ram);
	f->store_32(s.ppu_oam.size());
	f->store_buffer(s.ppu_oam);

	// Mapper
	f->store_32(static_cast<uint32_t>(s.mapper_data.size()));
	if (!s.mapper_data.empty()) {
		PackedByteArray m_buf;
		m_buf.resize(s.mapper_data.size());
		for (size_t i = 0; i < s.mapper_data.size(); ++i) {
			m_buf.set(i, s.mapper_data[i]);
		}
		f->store_buffer(m_buf);
	}

	f->close();
	UtilityFunctions::print("Saved state slot ", slot, " to ", state_path.get_file());
	return true;
}

bool NESCPU::load_state_slot(int slot) {
	if (!rom_loaded || current_rom_path.is_empty()) {
		return false;
	}

	String state_path = current_rom_path.get_basename() + vformat(".slot%d.state", slot);
	if (!FileAccess::file_exists(state_path)) {
		return false;
	}

	Ref<FileAccess> f = FileAccess::open(state_path, FileAccess::READ);
	if (f.is_null() || f->get_32() != 0x53454E01) {
		return false;
	}

	SaveState s;
	s.valid = true;

	// CPU
	s.a = f->get_32(); s.x = f->get_32(); s.y = f->get_32();
	s.pc = f->get_32(); s.sp = f->get_32();
	s.nmi_pending = f->get_8() != 0;
	s.c_flag = f->get_8() != 0; s.z_flag = f->get_8() != 0;
	s.i_flag = f->get_8() != 0; s.d_flag = f->get_8() != 0;
	s.v_flag = f->get_8() != 0; s.n_flag = f->get_8() != 0;
	s.cycles = f->get_32(); s.dma_stall_cycles = f->get_32();
	uint32_t mem_len = f->get_32();
	s.memory = f->get_buffer(mem_len);

	// PPU
	s.ppu_control = f->get_32(); s.ppu_mask = f->get_32();
	s.ppu_status = f->get_32(); s.ppu_oam_address = f->get_32();
	s.ppu_vram_address = f->get_32(); s.ppu_temporary_address = f->get_32();
	s.ppu_fine_x = f->get_32(); s.ppu_scroll_x = f->get_32();
	s.ppu_scroll_y = f->get_32(); s.ppu_read_buffer = f->get_32();
	s.ppu_open_bus = f->get_32(); s.ppu_dot = f->get_32();
	s.ppu_scanline = f->get_32(); s.ppu_frame = f->get_32();
	s.ppu_write_toggle = f->get_8() != 0;

	s.ppu_nametable_ram = f->get_buffer(f->get_32());
	s.ppu_palette_ram = f->get_buffer(f->get_32());
	s.ppu_oam = f->get_buffer(f->get_32());

	// Mapper
	uint32_t map_len = f->get_32();
	if (map_len > 0) {
		PackedByteArray m_buf = f->get_buffer(map_len);
		s.mapper_data.resize(m_buf.size());
		for (int i = 0; i < m_buf.size(); ++i) {
			s.mapper_data[i] = m_buf[i];
		}
	}

	f->close();
	restore_state(s);
	UtilityFunctions::print("Loaded state slot ", slot, " from ", state_path.get_file());
	return true;
}
