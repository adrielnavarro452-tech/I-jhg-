#include <stdint.h>
#define W 480
#define H 272
typedef struct { int fwd, turn, strafe, run, light, use, start; } Input;
void game_reset(void);
void game_update(const Input *in, float dt);
void game_render(uint32_t *fb, int stride);
void game_audio(int16_t *out, int frames);
