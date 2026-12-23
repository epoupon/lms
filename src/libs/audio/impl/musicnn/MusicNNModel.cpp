/*
 * Copyright (C) 2026 Emeric Poupon
 *
 * This file is part of LMS.
 *
 * LMS is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * LMS is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with LMS.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "MusicNNModel.hpp"

#include <string>

#include <onnxruntime_cxx_api.h>

#include "audio/Exception.hpp"

namespace lms::audio::musicnn
{
    namespace
    {
        constexpr std::size_t inputCount{ 3 };

        const std::array<std::int64_t, 3> melPatchShape{ 1,
                                                         static_cast<std::int64_t>(MusicNNModel::inputFrames),
                                                         static_cast<std::int64_t>(MusicNNModel::inputBands) };
        const std::array<std::int64_t, 2> embeddingShape{ 1,
                                                          static_cast<std::int64_t>(MusicNNModel::outputSize) };
        const std::array<std::int64_t, 1> useInputEmbeddingShape{ 1 };

        // Inputs that are not used by the model still have to be provided
        constexpr std::array<float, MusicNNModel::inputFrames * MusicNNModel::inputBands> unusedMelPatch{};
        constexpr std::array<float, MusicNNModel::outputSize> unusedEmbedding{};
    } // namespace

    struct MusicNNModel::Impl
    {
        Ort::Env env;
        Ort::SessionOptions sessionOptions;
        Ort::Session session;
        Ort::MemoryInfo memoryInfo;

        explicit Impl(const std::filesystem::path& onnxPath)
            : env{ ORT_LOGGING_LEVEL_ERROR, "MusicNN" }
            , session{ [&]() -> Ort::Session {
                sessionOptions.SetIntraOpNumThreads(1);
                sessionOptions.SetInterOpNumThreads(1);
                return Ort::Session{ env, onnxPath.c_str(), sessionOptions };
            }() }
            , memoryInfo{ Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault) }
        {
        }

        void run(std::span<const float> melPatch, std::span<const float> inputEmbedding, bool useInputEmbedding, const char* outputName, std::span<float> output)
        {
            const std::array<std::int64_t, 2> outputShape{ 1, static_cast<std::int64_t>(output.size()) };

            try
            {
                // const_cast: safe, inputs are not modified
                const std::array<Ort::Value, inputCount> inputTensors{
                    Ort::Value::CreateTensor<float>(memoryInfo, const_cast<float*>(melPatch.data()), melPatch.size(), melPatchShape.data(), melPatchShape.size()),
                    Ort::Value::CreateTensor<float>(memoryInfo, const_cast<float*>(inputEmbedding.data()), inputEmbedding.size(), embeddingShape.data(), embeddingShape.size()),
                    Ort::Value::CreateTensor<bool>(memoryInfo, &useInputEmbedding, 1, useInputEmbeddingShape.data(), useInputEmbeddingShape.size())
                };
                Ort::Value outputTensor{ Ort::Value::CreateTensor<float>(memoryInfo, output.data(), output.size(), outputShape.data(), outputShape.size()) };

                constexpr std::array<const char*, inputCount> inputNames{ "mel_patch", "input_embedding", "use_input_embedding" };
                session.Run(Ort::RunOptions{ nullptr },
                            inputNames.data(), inputTensors.data(), inputTensors.size(),
                            &outputName, &outputTensor, 1);
            }
            catch (const Ort::Exception& e)
            {
                throw audio::Exception{ std::string{ "ONNX inference failed: " } + e.what() };
            }
        }
    };

    MusicNNModel::MusicNNModel(const std::filesystem::path& onnxPath)
    {
        try
        {
            _impl = std::make_unique<Impl>(onnxPath);
        }
        catch (const Ort::Exception& e)
        {
            throw audio::Exception{ std::string{ "Failed to load ONNX model '" } + onnxPath.string() + "': " + e.what() };
        }

        // Models exported for the previous versions only have the mel patch as input
        if (_impl->session.GetInputCount() != inputCount)
            throw audio::Exception{ "Unsupported MusicNN model '" + onnxPath.string() + "'" };
    }

    MusicNNModel::~MusicNNModel() = default;

    std::array<float, MusicNNModel::outputSize> MusicNNModel::forward(
        std::span<const float, inputFrames * inputBands> melPatch) const
    {
        std::array<float, outputSize> result{};
        _impl->run(melPatch, unusedEmbedding, false, "embedding", result);

        return result;
    }

    std::array<float, MusicNNModel::tagCount> MusicNNModel::computeTagScores(std::span<const float, outputSize> embedding) const
    {
        std::array<float, tagCount> result{};
        _impl->run(unusedMelPatch, embedding, true, "tag_scores", result);

        return result;
    }
} // namespace lms::audio::musicnn
