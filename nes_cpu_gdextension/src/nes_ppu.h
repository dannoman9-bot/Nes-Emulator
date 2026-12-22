#ifndef NES_PPU_H
#define NES_PPU_H

#include <vector>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>

class Mapper;

namespace godot {

class NESPPU : public Node {
    GDCLASS(NESPPU, Node)

private:
    Mapper *mapper = nullptr;
    int control = 0;
    int mask = 0;
    int status = 0;
    int oam_address = 0;
    PackedByteArray pattern_ram;
    PackedByteArray nametable_ram;
    PackedByteArray palette_ram;
    PackedByteArray oam;
    int vram_address = 0;
    int temporary_address = 0;
    int fine_x = 0;
    int scroll_x = 0;
    int scroll_y = 0;
    bool write_toggle = false;
    int read_buffer = 0;
    int open_bus = 0;
    int dot = 0;
    int scanline = 261;
    int frame = 0;
    // Scroll state recorded for each scanline.
    std::vector<int> scanline_scroll_x;
    std::vector<int> scanline_scroll_y;
    std::vector<int> scanline_vram_address;
    std::vector<int> scanline_fine_x;

    static constexpr int DOTS_PER_SCANLINE = 341;
    static constexpr int SCANLINES_PER_FRAME = 262;
    static constexpr int VBLANK_SCANLINE = 241;
    static constexpr int PRE_RENDER_SCANLINE = 261;
    
    int status_reads_this_frame = 0;
    int last_status_returned = 0;
    int last_report_frame = -1;

protected:
    static void _bind_methods();

public:
    NESPPU() = default;
    ~NESPPU() = default;

    void set_mapper(Mapper *new_mapper);
    int get_pattern_byte(int address) const;
    
    int mirroring = 0; // 0 = horizontal, 1 = vertical
    bool four_screen = false;
    
    void set_mirroring(int value);
    int get_mirroring() const;
   
    void set_four_screen(bool value);
    bool get_four_screen() const;
    
    PackedInt32Array get_scanline_vram_address() const;
    PackedInt32Array get_scanline_fine_x() const;
    
    PackedInt32Array get_scanline_scroll_x() const;
    PackedInt32Array get_scanline_scroll_y() const;
    
    void test_mirroring();
    void _ready() override;
    void clock(int ppu_cycles);
    int cpu_read_register(int register_address);
    void cpu_write_register(int register_address, int value);
    int ppu_read(int address) const;
    void ppu_write(int address, int value);

    int get_control() const; void set_control(int value);
    int get_mask() const; void set_mask(int value);
    int get_status() const; void set_status(int value);
    int get_oam_address() const; void set_oam_address(int value);
    PackedByteArray get_pattern_ram() const; void set_pattern_ram(const PackedByteArray &value);
    PackedByteArray get_nametable_ram() const; void set_nametable_ram(const PackedByteArray &value);
    PackedByteArray get_palette_ram() const; void set_palette_ram(const PackedByteArray &value);
    PackedByteArray get_oam() const; void set_oam(const PackedByteArray &value);
    int get_vram_address() const; void set_vram_address(int value);
    int get_temporary_address() const; void set_temporary_address(int value);
    int get_fine_x() const; void set_fine_x(int value);
    int get_scroll_x() const; void set_scroll_x(int value);
    int get_scroll_y() const; void set_scroll_y(int value);
    bool get_write_toggle() const; void set_write_toggle(bool value);
    int get_read_buffer() const; void set_read_buffer(int value);
    int get_open_bus() const; void set_open_bus(int value);
    int get_dot() const; void set_dot(int value);
    int get_scanline() const; void set_scanline(int value);
    int get_frame() const; void set_frame(int value);
};

} // namespace godot

#endif
