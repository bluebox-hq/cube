#include <assert.h>
#include <math.h>

#include "net/voice_vad.h"

static double frame_energy(double db, int samples)
{
    double rms = 32768.0 * pow(10.0, db / 20.0);
    return rms * rms * samples;
}

int main(void)
{
    vad_t vad = {.noise_db = -60.0};
    int end = 0;
    for (int frame = 0; frame < 750; frame++) {
        double db = frame < 250 ? -45.0 : -34.0;
        end += VAD_FRAME_SAMPLES;
        assert(!vad_step(&vad, frame_energy(db, VAD_FRAME_SAMPLES), VAD_FRAME_SAMPLES, end));
    }

    assert(vad.calibrated);
    assert(!vad.talking);
    assert(vad.noise_db > -40.0);
    return 0;
}
