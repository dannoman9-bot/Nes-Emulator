// src/mapper.cpp
#include "mapper.h"

Mapper::Mapper(std::vector<uint8_t> prg, std::vector<uint8_t> chr, int prg_banks, int chr_banks)
	: prg_rom(std::move(prg)),
	  chr_mem(std::move(chr)),
	  prg_bank_count(prg_banks),
	  chr_bank_count(chr_banks) {
	if (chr_bank_count == 0) {
		chr_mem.resize(0x2000, 0); // 8KB writable CHR RAM
		has_chr_ram = true;
	}
}

bool Mapper::ppu_read(uint16_t addr, uint8_t &data) {
	if (addr < 0x2000 && !chr_mem.empty()) {
		data = chr_mem[addr % chr_mem.size()];
		return true;
	}
	return false;
}

bool Mapper::ppu_write(uint16_t addr, uint8_t data) {
	if (addr < 0x2000 && has_chr_ram) {
		chr_mem[addr & 0x1FFF] = data;
		return true;
	}
	return false;
}

// ============================================================================
// Mapper 0: NROM
// ============================================================================
bool MapperNROM::cpu_read(uint16_t addr, uint8_t &data) {
	if (addr >= 0x8000 && !prg_rom.empty()) {
		// Handles both 16KB (mirrored) and 32KB NROM cartridges
		uint32_t mask = (prg_bank_count > 1) ? 0x7FFF : 0x3FFF;
		data = prg_rom[(addr - 0x8000) & mask];
		return true;
	}
	return false;
}

bool MapperNROM::cpu_write(uint16_t addr, uint8_t /*data*/) {
	// NROM has no mapper registers; absorb writes to ROM space so they don't corrupt memory
	return addr >= 0x8000;
}

// ============================================================================
// Mapper 2: UxROM
// ============================================================================
bool MapperUxROM::cpu_read(uint16_t addr, uint8_t &data) {
	if (addr >= 0x8000 && addr <= 0xBFFF) {
		// Switchable 16KB bank at $8000-$BFFF
		uint32_t offset = static_cast<uint32_t>(prg_bank_select) * 0x4000 + (addr & 0x3FFF);
		data = prg_rom[offset % prg_rom.size()];
		return true;
	}
	if (addr >= 0xC000) {
		// Fixed to the LAST 16KB bank at $C000-$FFFF
		uint32_t last_bank = (prg_bank_count > 0) ? (prg_bank_count - 1) : 0;
		uint32_t offset = last_bank * 0x4000 + (addr & 0x3FFF);
		data = prg_rom[offset % prg_rom.size()];
		return true;
	}
	return false;
}

bool MapperUxROM::cpu_write(uint16_t addr, uint8_t data) {
	if (addr >= 0x8000) {
		if (prg_bank_count > 0) {
			prg_bank_select = data % prg_bank_count;
		}
		return true;
	}
	return false;
}

// ============================================================================
// Mapper 3: CNROM
// ============================================================================
bool MapperCNROM::cpu_read(uint16_t addr, uint8_t &data) {
	if (addr >= 0x8000 && !prg_rom.empty()) {
		uint32_t mask = (prg_bank_count > 1) ? 0x7FFF : 0x3FFF;
		data = prg_rom[(addr - 0x8000) & mask];
		return true;
	}
	return false;
}

bool MapperCNROM::cpu_write(uint16_t addr, uint8_t data) {
	if (addr >= 0x8000) {
		if (chr_bank_count > 0) {
			chr_bank_select = data % chr_bank_count;
		}
		return true;
	}
	return false;
}

bool MapperCNROM::ppu_read(uint16_t addr, uint8_t &data) {
	if (addr < 0x2000 && !chr_mem.empty()) {
		uint32_t offset = static_cast<uint32_t>(chr_bank_select) * 0x2000 + (addr & 0x1FFF);
		data = chr_mem[offset % chr_mem.size()];
		return true;
	}
	return false;
}

// ============================================================================
// Factory
// ============================================================================
std::unique_ptr<Mapper> create_mapper(
	int mapper_id,
	std::vector<uint8_t> prg,
	std::vector<uint8_t> chr,
	int prg_banks,
	int chr_banks
) {
	switch (mapper_id) {
		case 0:
			return std::make_unique<MapperNROM>(std::move(prg), std::move(chr), prg_banks, chr_banks);
      case 1:
         return std::make_unique<MapperMMC1>(std::move(prg), std::move(chr), prg_banks, chr_banks);
		case 2:
			return std::make_unique<MapperUxROM>(std::move(prg), std::move(chr), prg_banks, chr_banks);
		case 3:
			return std::make_unique<MapperCNROM>(std::move(prg), std::move(chr), prg_banks, chr_banks);
  		case 4:
			return std::make_unique<MapperMMC3>(std::move(prg), std::move(chr), prg_banks, chr_banks);

		default:
			return nullptr;
	}
}


// ============================================================================
// Mapper 1: MMC1
// ============================================================================
MapperMMC1::MapperMMC1(std::vector<uint8_t> prg, std::vector<uint8_t> chr, int prg_banks, int chr_banks)
	: Mapper(std::move(prg), std::move(chr), prg_banks, chr_banks) {
	prg_ram.resize(0x2000, 0); // 8KB cartridge RAM ($6000-$7FFF)
	update_mirroring();
}

void MapperMMC1::update_mirroring() {
	// MMC1 mirroring bits: 0 = one-screen lower, 1 = one-screen upper, 2 = vertical, 3 = horizontal
	switch (control & 0x03) {
		case 2:
			mirroring_mode = 1; // Vertical (matches NESPPU mirroring == 1)
			break;
		case 3:
			mirroring_mode = 0; // Horizontal (matches NESPPU mirroring == 0)
			break;
		default:
			// Basic fallback for single-screen mirroring until single-screen is added to NESPPU
			mirroring_mode = 0;
			break;
	}
}

int MapperMMC1::get_mirroring() const {
	return mirroring_mode;
}

bool MapperMMC1::cpu_read(uint16_t addr, uint8_t &data) {
	// $6000-$7FFF: 8KB PRG RAM
	if (addr >= 0x6000 && addr <= 0x7FFF) {
		data = prg_ram[addr & 0x1FFF];
		return true;
	}

	if (addr >= 0x8000 && !prg_rom.empty()) {
		uint8_t prg_mode = (control >> 2) & 0x03;
		uint32_t bank_select = prg_bank & 0x0F;

		if (prg_mode == 0 || prg_mode == 1) {
			// 32KB mode: ignore low bit of bank_select
			uint32_t bank32 = (bank_select >> 1);
			uint32_t offset = bank32 * 0x8000 + (addr & 0x7FFF);
			data = prg_rom[offset % prg_rom.size()];
		} else if (prg_mode == 2) {
			// Fix first 16KB bank at $8000, switch 16KB bank at $C000
			if (addr < 0xC000) {
				data = prg_rom[addr & 0x3FFF];
			} else {
				uint32_t offset = bank_select * 0x4000 + (addr & 0x3FFF);
				data = prg_rom[offset % prg_rom.size()];
			}
		} else {
			// Mode 3 (default): switch 16KB bank at $8000, fix last 16KB bank at $C000
			if (addr < 0xC000) {
				uint32_t offset = bank_select * 0x4000 + (addr & 0x3FFF);
				data = prg_rom[offset % prg_rom.size()];
			} else {
				uint32_t last_bank = (prg_bank_count > 0) ? (prg_bank_count - 1) : 0;
				uint32_t offset = last_bank * 0x4000 + (addr & 0x3FFF);
				data = prg_rom[offset % prg_rom.size()];
			}
		}
		return true;
	}
	return false;
}

bool MapperMMC1::cpu_write(uint16_t addr, uint8_t data) {
	// $6000-$7FFF: 8KB PRG RAM
	if (addr >= 0x6000 && addr <= 0x7FFF) {
		prg_ram[addr & 0x1FFF] = data;
		return true;
	}

	if (addr >= 0x8000) {
		// Bit 7 set: reset shift register and force PRG mode 3
		if ((data & 0x80) != 0) {
			shift_register = 0x10;
			control |= 0x0C;
			update_mirroring();
			return true;
		}

		// Shift bit 0 into the 5-bit register (LSB first)
		bool complete = (shift_register & 1) != 0;
		shift_register = (shift_register >> 1) | ((data & 1) << 4);

		if (complete) {
			uint8_t value = shift_register & 0x1F;
			if (addr <= 0x9FFF) {
				control = value;
				update_mirroring();
			} else if (addr <= 0xBFFF) {
				chr_bank_0 = value;
			} else if (addr <= 0xDFFF) {
				chr_bank_1 = value;
			} else {
				prg_bank = value;
			}
			shift_register = 0x10;
		}
		return true;
	}
	return false;
}

bool MapperMMC1::ppu_read(uint16_t addr, uint8_t &data) {
	if (addr < 0x2000 && !chr_mem.empty()) {
		if (has_chr_ram) {
			data = chr_mem[addr & 0x1FFF];
			return true;
		}

		bool chr_4kb_mode = (control & 0x10) != 0;
		if (!chr_4kb_mode) {
			// 8KB CHR mode: ignore low bit of chr_bank_0
			uint32_t bank8 = (chr_bank_0 >> 1);
			uint32_t offset = bank8 * 0x2000 + (addr & 0x1FFF);
			data = chr_mem[offset % chr_mem.size()];
		} else {
			// Two independent 4KB CHR banks ($0000-$0FFF and $1000-$1FFF)
			if (addr < 0x1000) {
				uint32_t offset = static_cast<uint32_t>(chr_bank_0) * 0x1000 + (addr & 0x0FFF);
				data = chr_mem[offset % chr_mem.size()];
			} else {
				uint32_t offset = static_cast<uint32_t>(chr_bank_1) * 0x1000 + (addr & 0x0FFF);
				data = chr_mem[offset % chr_mem.size()];
			}
		}
		return true;
	}
	return false;
}


// ============================================================================
// Mapper 4: MMC3
// ============================================================================
MapperMMC3::MapperMMC3(std::vector<uint8_t> prg, std::vector<uint8_t> chr, int prg_banks, int chr_banks)
	: Mapper(std::move(prg), std::move(chr), prg_banks, chr_banks) {
	prg_ram.resize(0x2000, 0);
	update_banks();
}

void MapperMMC3::update_banks() {
	uint32_t num_8k_prg = prg_rom.size() / 0x2000;
	if (num_8k_prg == 0) return;

	uint32_t r6 = registers[6] % num_8k_prg;
	uint32_t r7 = registers[7] % num_8k_prg;
	uint32_t second_last = (num_8k_prg >= 2) ? (num_8k_prg - 2) : 0;
	uint32_t last = num_8k_prg - 1;

	// PRG bank mode (bit 6 of bank_select)
	if ((bank_select & 0x40) == 0) {
		prg_offsets[0] = r6 * 0x2000;
		prg_offsets[1] = r7 * 0x2000;
		prg_offsets[2] = second_last * 0x2000;
		prg_offsets[3] = last * 0x2000;
	} else {
		prg_offsets[0] = second_last * 0x2000;
		prg_offsets[1] = r7 * 0x2000;
		prg_offsets[2] = r6 * 0x2000;
		prg_offsets[3] = last * 0x2000;
	}

	uint32_t num_1k_chr = chr_mem.size() / 0x0400;
	if (num_1k_chr == 0) return;

	// CHR inversion mode (bit 7 of bank_select)
	if ((bank_select & 0x80) == 0) {
		chr_offsets[0] = ((registers[0] & 0xFE) % num_1k_chr) * 0x0400;
		chr_offsets[1] = ((registers[0] | 0x01) % num_1k_chr) * 0x0400;
		chr_offsets[2] = ((registers[1] & 0xFE) % num_1k_chr) * 0x0400;
		chr_offsets[3] = ((registers[1] | 0x01) % num_1k_chr) * 0x0400;
		chr_offsets[4] = (registers[2] % num_1k_chr) * 0x0400;
		chr_offsets[5] = (registers[3] % num_1k_chr) * 0x0400;
		chr_offsets[6] = (registers[4] % num_1k_chr) * 0x0400;
		chr_offsets[7] = (registers[5] % num_1k_chr) * 0x0400;
	} else {
		chr_offsets[0] = (registers[2] % num_1k_chr) * 0x0400;
		chr_offsets[1] = (registers[3] % num_1k_chr) * 0x0400;
		chr_offsets[2] = (registers[4] % num_1k_chr) * 0x0400;
		chr_offsets[3] = (registers[5] % num_1k_chr) * 0x0400;
		chr_offsets[4] = ((registers[0] & 0xFE) % num_1k_chr) * 0x0400;
		chr_offsets[5] = ((registers[0] | 0x01) % num_1k_chr) * 0x0400;
		chr_offsets[6] = ((registers[1] & 0xFE) % num_1k_chr) * 0x0400;
		chr_offsets[7] = ((registers[1] | 0x01) % num_1k_chr) * 0x0400;
	}
}

bool MapperMMC3::cpu_read(uint16_t addr, uint8_t &data) {
	if (addr >= 0x6000 && addr <= 0x7FFF) {
		data = prg_ram[addr & 0x1FFF];
		return true;
	}
	if (addr >= 0x8000 && !prg_rom.empty()) {
		uint32_t slot = (addr - 0x8000) / 0x2000;
		uint32_t offset = prg_offsets[slot] + (addr & 0x1FFF);
		data = prg_rom[offset % prg_rom.size()];
		return true;
	}
	return false;
}

bool MapperMMC3::cpu_write(uint16_t addr, uint8_t data) {
	if (addr >= 0x6000 && addr <= 0x7FFF) {
		prg_ram[addr & 0x1FFF] = data;
		return true;
	}
	if (addr >= 0x8000) {
		bool even = (addr & 1) == 0;
		if (addr <= 0x9FFF) {
			if (even) {
				bank_select = data;
			} else {
				registers[bank_select & 7] = data;
			}
			update_banks();
		} else if (addr <= 0xBFFF) {
			if (even) {
				// MMC3: 0 = Vertical (1), 1 = Horizontal (0)
				mirroring_mode = (data & 1) ? 0 : 1;
			}
		} else if (addr <= 0xDFFF) {
			if (even) {
				irq_latch = data;
			} else {
				irq_counter = 0;
				irq_reload = true;
			}
		} else {
			if (even) {
				irq_enabled = false;
				irq_asserted = false;
			} else {
				irq_enabled = true;
			}
		}
		return true;
	}
	return false;
}

bool MapperMMC3::ppu_read(uint16_t addr, uint8_t &data) {
	if (addr < 0x2000 && !chr_mem.empty()) {
		if (has_chr_ram) {
			data = chr_mem[addr & 0x1FFF];
			return true;
		}
		uint32_t slot = addr / 0x0400;
		uint32_t offset = chr_offsets[slot] + (addr & 0x03FF);
		data = chr_mem[offset % chr_mem.size()];
		return true;
	}
	return false;
}

void MapperMMC3::scanline_tick() {
	if (irq_counter == 0 || irq_reload) {
		irq_counter = irq_latch;
		irq_reload = false;
	} else {
		--irq_counter;
	}

	if (irq_counter == 0 && irq_enabled) {
		irq_asserted = true;
	}
}


// ============================================================================
// Mapper Save State Serialization
// ============================================================================
std::vector<uint8_t> Mapper::serialize_state() const {
	std::vector<uint8_t> out;
	if (has_chr_ram) {
		out.insert(out.end(), chr_mem.begin(), chr_mem.end());
	}
	return out;
}

void Mapper::deserialize_state(const std::vector<uint8_t> &data) {
	if (has_chr_ram && data.size() >= chr_mem.size()) {
		std::copy(data.begin(), data.begin() + chr_mem.size(), chr_mem.begin());
	}
}

std::vector<uint8_t> MapperUxROM::serialize_state() const {
	std::vector<uint8_t> out = Mapper::serialize_state();
	out.push_back(prg_bank_select);
	return out;
}

void MapperUxROM::deserialize_state(const std::vector<uint8_t> &data) {
	Mapper::deserialize_state(data);
	size_t base = has_chr_ram ? chr_mem.size() : 0;
	if (data.size() > base) {
		prg_bank_select = data[base];
	}
}

std::vector<uint8_t> MapperCNROM::serialize_state() const {
	std::vector<uint8_t> out = Mapper::serialize_state();
	out.push_back(chr_bank_select);
	return out;
}

void MapperCNROM::deserialize_state(const std::vector<uint8_t> &data) {
	Mapper::deserialize_state(data);
	size_t base = has_chr_ram ? chr_mem.size() : 0;
	if (data.size() > base) {
		chr_bank_select = data[base];
	}
}

std::vector<uint8_t> MapperMMC1::serialize_state() const {
	std::vector<uint8_t> out = Mapper::serialize_state();
	out.push_back(shift_register);
	out.push_back(control);
	out.push_back(chr_bank_0);
	out.push_back(chr_bank_1);
	out.push_back(prg_bank);
	out.insert(out.end(), prg_ram.begin(), prg_ram.end());
	return out;
}

void MapperMMC1::deserialize_state(const std::vector<uint8_t> &data) {
	Mapper::deserialize_state(data);
	size_t idx = has_chr_ram ? chr_mem.size() : 0;
	if (data.size() >= idx + 5 + prg_ram.size()) {
		shift_register = data[idx++];
		control = data[idx++];
		chr_bank_0 = data[idx++];
		chr_bank_1 = data[idx++];
		prg_bank = data[idx++];
		std::copy(data.begin() + idx, data.begin() + idx + prg_ram.size(), prg_ram.begin());
		update_mirroring();
	}
}

std::vector<uint8_t> MapperMMC3::serialize_state() const {
	std::vector<uint8_t> out = Mapper::serialize_state();
	out.push_back(bank_select);
	for (int i = 0; i < 8; ++i) out.push_back(registers[i]);
	out.push_back(static_cast<uint8_t>(mirroring_mode));
	out.push_back(irq_latch);
	out.push_back(irq_counter);
	out.push_back(irq_reload ? 1 : 0);
	out.push_back(irq_enabled ? 1 : 0);
	out.push_back(irq_asserted ? 1 : 0);
	out.insert(out.end(), prg_ram.begin(), prg_ram.end());
	return out;
}

void MapperMMC3::deserialize_state(const std::vector<uint8_t> &data) {
	Mapper::deserialize_state(data);
	size_t idx = has_chr_ram ? chr_mem.size() : 0;
	if (data.size() >= idx + 15 + prg_ram.size()) {
		bank_select = data[idx++];
		for (int i = 0; i < 8; ++i) registers[i] = data[idx++];
		mirroring_mode = static_cast<int8_t>(data[idx++]);
		irq_latch = data[idx++];
		irq_counter = data[idx++];
		irq_reload = data[idx++] != 0;
		irq_enabled = data[idx++] != 0;
		irq_asserted = data[idx++] != 0;
		std::copy(data.begin() + idx, data.begin() + idx + prg_ram.size(), prg_ram.begin());
		update_banks();
	}
}
