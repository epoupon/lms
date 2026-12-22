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

#include "MelFilterBank.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>

#include "audio/Exception.hpp"

namespace lms::audio::features
{
    namespace
    {
        // Slaney mel scale: linear below 1 kHz, logarithmic above
        constexpr float linearHzPerMel{ 200.F / 3.F };
        constexpr float logStartFreq{ 1000.F };
        constexpr float logStartMel{ logStartFreq / linearHzPerMel };
        const float logStep{ std::log(6.4F) / 27.F };

        float freqToMel(float freq)
        {
            if (freq < logStartFreq)
                return freq / linearHzPerMel;

            return logStartMel + std::log(freq / logStartFreq) / logStep;
        }

        float melToFreq(float mel)
        {
            if (mel < logStartMel)
                return mel * linearHzPerMel;

            return logStartFreq * std::exp(logStep * (mel - logStartMel));
        }
    } // namespace

    MelFilterBank::MelFilterBank(std::vector<Filter>&& _filters, std::size_t binCount)
        : _filters{ std::move(_filters) }
        , _binCount{ binCount }
    {
    }

    const MelFilterBank::Filter& MelFilterBank::getFilter(std::size_t m) const
    {
        return _filters.at(m);
    }

    std::size_t MelFilterBank::getFilterCount() const
    {
        return _filters.size();
    }

    std::size_t MelFilterBank::getBinCount() const
    {
        return _binCount;
    }

    float MelFilterBank::computeEnergy(std::size_t m, std::span<const float> input) const
    {
        if (input.size() != _binCount)
            throw Exception{ "Input size must be equal to the number of bins" };

        const auto& filter{ _filters.at(m) };
        assert(filter.leftBinIndex + filter.weights.size() <= input.size());

        float energy{};
        std::size_t bin{ filter.leftBinIndex };
        for (std::size_t i{}, n = filter.weights.size(); i < n; ++i, ++bin)
            energy += input[bin] * filter.weights[i];

        return energy;
    }

    MelFilterBank computeMelFilterBank(std::size_t nfft, std::size_t sampleRate, std::size_t filterCount, float fMin, float fMax)
    {
        const float nyquist{ sampleRate / 2.F };
        const float effectiveFMin{ (fMin <= 0.F) ? 0.F : fMin };
        const float effectiveFMax{ (fMax <= 0.F || fMax > nyquist) ? nyquist : fMax };
        const float melMin{ freqToMel(effectiveFMin) };
        const float melMax{ freqToMel(effectiveFMax) };

        // 1. mel points
        std::vector<float> melPoints(filterCount + 2);
        for (std::size_t i{}; i < melPoints.size(); ++i)
            melPoints[i] = melMin + i * (melMax - melMin) / (filterCount + 1);

        // 2. mel -> Hz
        std::vector<float> freqs(filterCount + 2);
        std::transform(melPoints.begin(), melPoints.end(), freqs.begin(), melToFreq);

        // 3. build filters
        const std::size_t binCount{ nfft / 2 + 1 };
        const float binWidth{ static_cast<float>(sampleRate) / nfft };
        std::vector<MelFilterBank::Filter> filters{ filterCount };

        for (std::size_t m{}; m < filterCount; ++m)
        {
            const float left{ freqs[m] };
            const float center{ freqs[m + 1] };
            const float right{ freqs[m + 2] };
            const float peak{ 2.F / (right - left) }; // unit area, in Hz

            // Low filters may be narrower than a bin: edges must not be rounded to bins
            const std::size_t leftBinIndex{ static_cast<std::size_t>(std::floor(left / binWidth)) + 1 };

            std::vector<float> filterWeights;
            for (std::size_t bin{ leftBinIndex }; bin < binCount && bin * binWidth < right; ++bin)
            {
                const float freq{ bin * binWidth };
                const float weight{ std::min((freq - left) / (center - left), (right - freq) / (right - center)) };
                filterWeights.push_back(peak * std::max(weight, 0.F));
            }

            filters[m] = MelFilterBank::Filter{ std::move(filterWeights), leftBinIndex };
        }

        return MelFilterBank{ std::move(filters), binCount };
    }
} // namespace lms::audio::features