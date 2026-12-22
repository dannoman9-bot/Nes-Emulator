#ifndef NES_APU_H
#define NES_APU_H

#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <cstdint>
#include <godot_cpp/classes/audio_stream_generator_playback.hpp>
#include <godot_cpp/classes/audio_stream_player.hpp>
#include <godot_cpp/classes/node.hpp>

namespace godot {

class NESAPU : public Node {
	GDCLASS(NESAPU, Node)

private:
   double sample_accumulator = 0.0;
   PackedVector2Array sample_buffer;
   mutable float lp_filter = 0.0f;
   mutable float hp_filter = 0.0f;
   bool odd_cycle = false;
	struct PulseChannel {
		bool enabled = false;
		uint8_t duty = 0;
		bool length_halt = false; // Also envelope loop
		bool constant_volume = false;
		uint8_t volume = 0;

		uint16_t timer_period = 0;
		uint16_t timer_value = 0;
		uint8_t duty_step = 0;
		uint8_t length_counter = 0;

		// Envelope
		bool envelope_start = false;
		uint8_t envelope_divider = 0;
		uint8_t envelope_decay = 0;

		// Sweep
		bool sweep_enabled = false;
		uint8_t sweep_period = 0;
		bool sweep_negate = false;
		uint8_t sweep_shift = 0;
		bool sweep_reload = false;
		uint8_t sweep_divider = 0;
		bool is_channel_1 = true;

		void clock_timer();
		void clock_envelope();
		void clock_length();
		void clock_sweep();
		uint8_t output() const;
	};

	struct TriangleChannel {
		bool enabled = false;
		bool control_flag = false; // Also length halt
		uint8_t linear_reload_value = 0;
		uint8_t linear_counter = 0;
		bool linear_reload_flag = false;

		uint16_t timer_period = 0;
		uint16_t timer_value = 0;
		uint8_t sequence_step = 0;
		uint8_t length_counter = 0;

		void clock_timer();
		void clock_linear();
		void clock_length();
		uint8_t output() const;
	};

	struct NoiseChannel {
		bool enabled = false;
		bool length_halt = false;
		bool constant_volume = false;
		uint8_t volume = 0;
		bool mode = false;

		uint16_t timer_period = 4;
		uint16_t timer_value = 0;
		uint16_t shift_register = 1;
		uint8_t length_counter = 0;

		bool envelope_start = false;
		uint8_t envelope_divider = 0;
		uint8_t envelope_decay = 0;

		void clock_timer();
		void clock_envelope();
		void clock_length();
		uint8_t output() const;
	};

	PulseChannel pulse1;
	PulseChannel pulse2;
	TriangleChannel triangle;
	NoiseChannel noise;

	uint8_t status = 0;
	bool frame_counter_mode = false; // false = 4-step, true = 5-step
	uint32_t frame_step_cycles = 0;
	uint8_t frame_step = 0;

	static constexpr double CPU_CLOCK_HZ = 1789773.0;
	static constexpr double SAMPLE_RATE_HZ = 44100.0;
	static constexpr double CYCLES_PER_SAMPLE = CPU_CLOCK_HZ / SAMPLE_RATE_HZ;

	NodePath audio_player_path;
	AudioStreamPlayer *audio_player = nullptr;
	Ref<AudioStreamGeneratorPlayback> playback;

	void clock_quarter_frame();
	void clock_half_frame();
	float mix_output() const;

protected:
	static void _bind_methods();

public:
   void set_speed_scale(double scale);

	NESAPU();
	~NESAPU() override = default;

	void _ready() override;
	void clock(int cpu_cycles);
	void cpu_write_register(int address, int value);
	int cpu_read_status();

	void set_audio_player_path(const NodePath &path);
	NodePath get_audio_player_path() const;
};

} // namespace godot

#endif
