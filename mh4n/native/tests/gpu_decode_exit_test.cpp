// BUG-01: the decode pool's threads must end with the process. They used to be detached and asleep on a condition
// variable that the static destructor then destroyed, so the process never exited. The hang is at exit, after the
// case passed: ctest's timeout reports it. (A binary of its own: the pool reads MH4N_DECODE_THREADS once.)
#include <doctest/doctest.h>

#include <cstdlib>
#include <vector>

#include "gpu/texture/decode.h"

TEST_CASE("a decode on the pool's threads does not keep the process from exiting") {
#ifdef _WIN32
    _putenv_s("MH4N_DECODE_THREADS", "2");
#else
    setenv("MH4N_DECODE_THREADS", "2", 1);
#endif
    std::vector<mh4n::u8> source(256 * 256 * 4), out;
    CHECK(mh4n::gpu::texture::DecodeToRgba8(source.data(), source.size(), 256, 256,
                                            mh4n::gpu::texture::Format::RGBA8, out));
}
