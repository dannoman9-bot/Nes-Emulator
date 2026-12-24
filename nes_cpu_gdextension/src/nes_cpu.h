#ifndef NES_CPU_H
#define NES_CPU_H

#include "mapper.h"
#include <memory>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>

namespace godot {

class NESAPU;
class NESPPU;

// Ricoh 2A03 CPU node. PPU stays a separate node named "PPU" and is
// reached with the same method/property names the GDScript used.
class NESCPU : public Node {
	GDCLASS(NESCPU, Node)

private:
	bool controller_strobe = false;
	int controller_buttons = 0; // Lower 8 bits = Player 1, Upper 8 bits = Player 2
	int controller_shift_register = 0;
	int controller2_shift_register = 0;

   
   struct SaveState {
		bool valid = false;
		// CPU
		int a = 0, x = 0, y = 0, pc = 0, sp = 0xFD;
		bool nmi_pending = false, c_flag = false, z_flag = false, i_flag = true;
		bool d_flag = false, v_flag = false, n_flag = false;
		int cycles = 0, dma_stall_cycles = 0;
		PackedByteArray memory;

		// PPU
		int ppu_control = 0, ppu_mask = 0, ppu_status = 0, ppu_oam_address = 0;
		int ppu_vram_address = 0, ppu_temporary_address = 0, ppu_fine_x = 0;
		int ppu_scroll_x = 0, ppu_scroll_y = 0, ppu_read_buffer = 0, ppu_open_bus = 0;
		int ppu_dot = 0, ppu_scanline = 261, ppu_frame = 0;
		bool ppu_write_toggle = false;
		PackedByteArray ppu_nametable_ram, ppu_palette_ram, ppu_oam;

		// Mapper
		std::vector<uint8_t> mapper_data;
	};

	SaveState quick_state;
	SaveState capture_state() const;
	void restore_state(const SaveState &state);

   
   double speed_scale = 1.0;
   
   String current_rom_path;
   bool has_battery = false;
   void save_battery_ram();
   void load_battery_ram();

	std::unique_ptr<Mapper> mapper;
	Node *ppu = nullptr;
	NESPPU *native_ppu = nullptr;
	NESAPU *apu = nullptr;

	int a = 0;
	int x = 0;
	int y = 0;
	int pc = 0;
	int sp = 0xFD;

	bool nmi_pending = false;
	bool c_flag = false;
	bool z_flag = false;
	bool i_flag = true;
	bool d_flag = false;
	bool v_flag = false;
	bool n_flag = false;

	int cycles = 0;
	PackedByteArray memory;
	int debug_instruction_count = 0;
	bool last_opcode_supported = true;
	bool suppress_unknown_opcode_warnings = false;

	bool rom_loaded = false;
	double cycle_accumulator = 0.0;

	int dma_stall_cycles = 0;

	static constexpr double CPU_FREQUENCY = 1789773.0;
	static constexpr int MAX_INSTRUCTIONS_PER_FRAME = 29830;

	void int_flags(int value);
	int set_nz(int value);
	void push_byte(int value);
	int pop_byte();
	void push_word(int value);
	int pop_word();
	int get_status() const;
	void set_status(int value);

	int fetch_byte();
	int fetch_word();
	void branch(bool condition);
	void compare_register(int reg, int value);
	void adc(int value);
	void sbc(int value);

	int read_zero_page();
	int read_zero_page_x();
	int read_zero_page_y();
	int read_absolute();
	int read_absolute_x();
	int read_absolute_y();
	int indirect_x_address();
	int indirect_y_address();
	int read_indirect_x();
	int read_indirect_y();

	int asl(int value);
	int lsr(int value);
	int rol(int value);
	int ror(int value);

	void latch_controller();
	int read_controller();
	int read_controller2();
	void write_controller(int value);
	void perform_oam_dma(int page);

protected:
	static void _bind_methods();

public:
	void save_quick_state();
	bool load_quick_state();
	bool save_state_slot(int slot = 0);
	bool load_state_slot(int slot = 0);


   
   void set_speed_scale(double value);
   double get_speed_scale() const;

   void _exit_tree() override;

	NESCPU();
	~NESCPU();

	void _ready() override;
	void _process(double delta) override;

	void _on_ppu_nmi_requested();

	int read_byte(int address);
	void write_byte(int address, int value);
	void cpu_step();
	void reset();
	void load_program(const PackedByteArray &program, int start_address = 0x8000);
	bool load_ines_rom(const String &path);
	void set_controller_buttons(int buttons);
	void set_suppress_unknown_opcode_warnings(bool value);
	bool get_suppress_unknown_opcode_warnings() const;

	int get_a() const;
	void set_a(int value);
	int get_x() const;
	void set_x(int value);
	int get_y() const;
	void set_y(int value);
	int get_pc() const;
	void set_pc(int value);
	int get_sp() const;
	void set_sp(int value);
	int get_cycles() const;
	bool get_rom_loaded() const;
	bool get_nmi_pending() const;
};

} // namespace godot

#endif
