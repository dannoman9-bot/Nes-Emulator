// src/mapper.h
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

class Mapper {
public:
   virtual std::vector<uint8_t> serialize_state() const;
   virtual void deserialize_state(const std::vector<uint8_t> &data);

   virtual const std::vector<uint8_t> *get_prg_ram() const { return nullptr; }
   virtual void load_prg_ram(const std::vector<uint8_t> &/*data*/) {}

   virtual void scanline_tick() {}
   virtual bool irq_pending() const { return false; }
   virtual void clear_irq() {}

	Mapper(std::vector<uint8_t> prg, std::vector<uint8_t> chr, int prg_banks, int chr_banks);
	virtual ~Mapper() = default;

	virtual bool cpu_read(uint16_t addr, uint8_t &data) = 0;
	virtual bool cpu_write(uint16_t addr, uint8_t data) = 0;
	virtual bool ppu_read(uint16_t addr, uint8_t &data);
	virtual bool ppu_write(uint16_t addr, uint8_t data);

	// Returns -1 to keep the iNES header mirroring, or 0 (Horizontal) / 1 (Vertical)
	virtual int get_mirroring() const { return -1; }

protected:
	std::vector<uint8_t> prg_rom;
	std::vector<uint8_t> chr_mem;
	int prg_bank_count = 0;
	int chr_bank_count = 0;
	bool has_chr_ram = false;
};

// Mapper 0: NROM (Super Mario Bros., Donkey Kong, Ice Climber)
class MapperNROM : public Mapper {
public:
	using Mapper::Mapper;
	bool cpu_read(uint16_t addr, uint8_t &data) override;
	bool cpu_write(uint16_t addr, uint8_t data) override;
};

// Mapper 2: UxROM (Contra, Castlevania, Mega Man, DuckTales)
class MapperUxROM : public Mapper {
public:
	using Mapper::Mapper;
	bool cpu_read(uint16_t addr, uint8_t &data) override;
	bool cpu_write(uint16_t addr, uint8_t data) override;
   std::vector<uint8_t> serialize_state() const override;
   void deserialize_state(const std::vector<uint8_t> &data) override;


private:
	uint8_t prg_bank_select = 0;
};

// Mapper 3: CNROM (Paperboy, Arkanoid, Solomon's Key)
class MapperCNROM : public Mapper {
public:
	using Mapper::Mapper;
	bool cpu_read(uint16_t addr, uint8_t &data) override;
	bool cpu_write(uint16_t addr, uint8_t data) override;
	bool ppu_read(uint16_t addr, uint8_t &data) override;
   std::vector<uint8_t> serialize_state() const override;
   void deserialize_state(const std::vector<uint8_t> &data) override;


private:
	uint8_t chr_bank_select = 0;
};

// Factory function to instantiate the right mapper by iNES ID
std::unique_ptr<Mapper> create_mapper(
	int mapper_id,
	std::vector<uint8_t> prg,
	std::vector<uint8_t> chr,
	int prg_banks,
	int chr_banks
);


// Mapper 1: MMC1 (The Legend of Zelda, Metroid, Mega Man 2, Tetris)
class MapperMMC1 : public Mapper {
public:
	MapperMMC1(std::vector<uint8_t> prg, std::vector<uint8_t> chr, int prg_banks, int chr_banks);
	bool cpu_read(uint16_t addr, uint8_t &data) override;
	bool cpu_write(uint16_t addr, uint8_t data) override;
	bool ppu_read(uint16_t addr, uint8_t &data) override;
	int get_mirroring() const override;
   const std::vector<uint8_t> *get_prg_ram() const override { return &prg_ram; }
   void load_prg_ram(const std::vector<uint8_t> &data) override {
   	if (data.size() == prg_ram.size()) {
   		prg_ram = data;
   	}
   }
   std::vector<uint8_t> serialize_state() const override;
   void deserialize_state(const std::vector<uint8_t> &data) override;



private:
	std::vector<uint8_t> prg_ram; // 8KB SRAM at $6000-$7FFF
	uint8_t shift_register = 0x10;
	uint8_t control = 0x0C; // Power-on default: fix last bank at $C000
	uint8_t chr_bank_0 = 0;
	uint8_t chr_bank_1 = 0;
	uint8_t prg_bank = 0;
	int mirroring_mode = -1;

	void update_mirroring();
};


// Mapper 4: MMC3 (Super Mario Bros. 3, Kirby's Adventure, Mega Man 3-6)
class MapperMMC3 : public Mapper {
public:
	MapperMMC3(std::vector<uint8_t> prg, std::vector<uint8_t> chr, int prg_banks, int chr_banks);
	bool cpu_read(uint16_t addr, uint8_t &data) override;
	bool cpu_write(uint16_t addr, uint8_t data) override;
	bool ppu_read(uint16_t addr, uint8_t &data) override;
	int get_mirroring() const override { return mirroring_mode; }

	void scanline_tick() override;
	bool irq_pending() const override { return irq_asserted; }
	void clear_irq() override { irq_asserted = false; }
   const std::vector<uint8_t> *get_prg_ram() const override { return &prg_ram; }
   void load_prg_ram(const std::vector<uint8_t> &data) override {
   	if (data.size() == prg_ram.size()) {
   		prg_ram = data;
   	}
   }
   std::vector<uint8_t> serialize_state() const override;
   void deserialize_state(const std::vector<uint8_t> &data) override;



private:
	std::vector<uint8_t> prg_ram; // 8KB SRAM at $6000-$7FFF
	uint8_t bank_select = 0;
	uint8_t registers[8] = {0};
	uint32_t prg_offsets[4] = {0};
	uint32_t chr_offsets[8] = {0};
	int mirroring_mode = -1;

	uint8_t irq_latch = 0;
	uint8_t irq_counter = 0;
	bool irq_reload = false;
	bool irq_enabled = false;
	bool irq_asserted = false;

	void update_banks();
};
