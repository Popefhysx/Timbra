// Recorder's stem separator: a thin command-line wrapper around demucs.cpp (MIT,
// https://github.com/sevagh/demucs.cpp) running Meta's htdemucs model.
//
//   recorder-stems <model.bin> <input.f32> <output prefix> <threads>
//
// Input: raw 32-bit float, interleaved stereo, 44.1 kHz (the model's rate).
// Output: <prefix>.drums.f32, .bass.f32, .other.f32, .vocals.f32 in the same format.
// Progress lines from each worker thread go to stdout: "[THREAD n] ( 42.000%) …".
#include "model.hpp"
#include "tensor.hpp"
#include "threaded_inference.hpp"
#include <Eigen/Dense>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, const char **argv)
{
    if (argc != 5)
    {
        std::cerr << "usage: " << argv[0] << " <model.bin> <input.f32> <output prefix> <threads>" << std::endl;
        return 2;
    }
    std::ifstream in(argv[2], std::ios::binary | std::ios::ate);
    if (!in) { std::cerr << "can't read " << argv[2] << std::endl; return 1; }
    const std::streamsize bytes = in.tellg();
    in.seekg(0);
    const long frames = (long)(bytes / (sizeof(float) * 2));
    if (frames < 4410) { std::cerr << "input too short" << std::endl; return 1; }
    std::vector<float> interleaved((size_t)frames * 2);
    in.read(reinterpret_cast<char *>(interleaved.data()), frames * 2 * (long)sizeof(float));

    Eigen::MatrixXf audio(2, frames);
    for (long i = 0; i < frames; ++i)
    {
        audio(0, i) = interleaved[2 * i];
        audio(1, i) = interleaved[2 * i + 1];
    }

    demucscpp::demucs_model model{};
    if (!demucscpp::load_demucs_model(argv[1], &model))
    {
        std::cerr << "can't load model " << argv[1] << std::endl;
        return 1;
    }
    int threads = std::max(1, std::stoi(argv[4]));
    // Very short clips can't be split across many threads (each segment needs real audio).
    threads = (int)std::min<long>(threads, std::max<long>(1, frames / (44100L * 4)));
    std::cout << "STARTING " << (model.is_4sources ? 4 : 6) << " sources, " << threads << " threads" << std::endl;

    Eigen::Tensor3dXf out = demucscppthreaded::threaded_inference(model, audio, threads);

    const char *names[] = {"drums", "bass", "other", "vocals", "guitar", "piano"};
    const int sources = model.is_4sources ? 4 : 6;
    for (int t = 0; t < sources; ++t)
    {
        for (long i = 0; i < frames; ++i)
        {
            interleaved[2 * i] = out(t, 0, i);
            interleaved[2 * i + 1] = out(t, 1, i);
        }
        std::string path = std::string(argv[3]) + "." + names[t] + ".f32";
        std::ofstream o(path, std::ios::binary);
        o.write(reinterpret_cast<const char *>(interleaved.data()), frames * 2 * (long)sizeof(float));
        if (!o) { std::cerr << "can't write " << path << std::endl; return 1; }
        std::cout << "WROTE " << names[t] << std::endl;
    }
    std::cout << "DONE" << std::endl;
    return 0;
}
