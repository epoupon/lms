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

#include <algorithm>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include "audio/Exception.hpp"

#include "features/MelFilterBank.hpp"

namespace lms::audio::features::tests
{
    constexpr float epsilon{ 1e-5F };

    constexpr std::size_t NFFT{ 2048 };
    constexpr std::size_t sampleRate{ 22050 };
    constexpr std::size_t filterCount{ 40 };

    TEST(MelFilterBank, sizeCheck)
    {
        const MelFilterBank bank{ computeMelFilterBank(NFFT, sampleRate, filterCount) };
        EXPECT_EQ(bank.getFilterCount(), filterCount);
        EXPECT_EQ(bank.getBinCount(), NFFT / 2 + 1);
    }

    TEST(MelFilterBank, differentSampleRates)
    {
        for (const std::size_t sr : { std::size_t{ 8000 }, std::size_t{ 16000 }, std::size_t{ 44100 }, std::size_t{ 48000 } })
        {
            const MelFilterBank bank{ computeMelFilterBank(NFFT, sr, filterCount) };
            EXPECT_EQ(bank.getFilterCount(), filterCount) << "sr=" << sr;
        }
    }

    TEST(MelFilterBank, nonNegativeWeights)
    {
        const MelFilterBank bank{ computeMelFilterBank(NFFT, sampleRate, filterCount) };

        for (std::size_t m{}; m < bank.getFilterCount(); ++m)
        {
            const auto& filter = bank.getFilter(m);
            for (float w : filter.weights)
                EXPECT_GE(w, 0.F) << "Filter " << m << " has negative weight: " << w;
        }
    }

    TEST(MelFilterBank, peaksAreNonZero)
    {
        const MelFilterBank bank{ computeMelFilterBank(NFFT, sampleRate, filterCount) };

        for (std::size_t m{}; m < bank.getFilterCount(); ++m)
        {
            const auto& filter{ bank.getFilter(m) };
            const float maxVal{ *std::max_element(filter.weights.begin(), filter.weights.end()) };

            EXPECT_GT(maxVal, 0.F) << "Filter " << m << " has zero peak value";
        }
    }

    TEST(MelFilterBank, matchesLibrosa)
    {
        struct TestCase
        {
            std::size_t filterIndex;
            std::size_t leftBinIndex;
            std::vector<float> weights;
        };

        // librosa.filters.mel(sr=16000, n_fft=512, n_mels=96)
        const std::vector<TestCase> testCases{
            { .filterIndex = 0, .leftBinIndex = 1, .weights = { 0.03199922F } },
            { .filterIndex = 1, .leftBinIndex = 1, .weights = { 0.0001585724F, 0.03184065F } },
            { .filterIndex = 30, .leftBinIndex = 30, .weights = { 0.004757172F, 0.02724205F } },
            { .filterIndex = 60, .leftBinIndex = 79, .weights = { 0.004132088F, 0.008986572F, 0.01093231F, 0.00623104F, 0.001529766F } },
        };

        const MelFilterBank bank{ computeMelFilterBank(512, 16000, 96) };
        for (const TestCase& testCase : testCases)
        {
            const auto& filter{ bank.getFilter(testCase.filterIndex) };

            EXPECT_EQ(filter.leftBinIndex, testCase.leftBinIndex) << "Filter " << testCase.filterIndex;
            ASSERT_EQ(filter.weights.size(), testCase.weights.size()) << "Filter " << testCase.filterIndex;
            for (std::size_t i{}; i < testCase.weights.size(); ++i)
                EXPECT_NEAR(filter.weights[i], testCase.weights[i], epsilon) << "Filter " << testCase.filterIndex << ", weight " << i;
        }
    }

    TEST(MelFilterBank, everyBinCovered)
    {
        const MelFilterBank bank{ computeMelFilterBank(NFFT, sampleRate, filterCount) };
        const std::size_t binCount{ bank.getBinCount() };

        std::vector<bool> covered(binCount, false);

        for (std::size_t m{}; m < bank.getFilterCount(); ++m)
        {
            const auto& filter{ bank.getFilter(m) };

            std::size_t bin{ filter.leftBinIndex };
            for (float w : filter.weights)
            {
                if (w > 0.F)
                    covered[bin] = true;

                ++bin;
            }
        }

        // Find actual covered range
        auto first{ std::find(covered.begin(), covered.end(), true) };
        auto last{ std::find(covered.rbegin(), covered.rend(), true).base() };

        ASSERT_NE(first, covered.end()); // sanity

        for (auto it = first; it != last; ++it)
        {
            EXPECT_TRUE(*it) << "A bin in the covered range is not covered by any filter";
        }
    }

    TEST(MelFilterBank, overlapAtMostTwo)
    {
        const MelFilterBank bank{ computeMelFilterBank(NFFT, sampleRate, filterCount) };
        const std::size_t binCount{ bank.getBinCount() };

        std::vector<std::size_t> overlap(binCount, 0);

        for (std::size_t m{}; m < bank.getFilterCount(); ++m)
        {
            const auto& filter{ bank.getFilter(m) };

            std::size_t bin{ filter.leftBinIndex };
            for (float w : filter.weights)
            {
                if (w > 0.F)
                    overlap[bin]++;
                ++bin;
            }
        }

        for (std::size_t k{}; k < binCount; ++k)
        {
            EXPECT_LE(overlap[k], 2) << "Bin " << k << " is covered by " << overlap[k] << " filters";
        }
    }

    TEST(MelFilterBank, flatSpectrumEnergySanity)
    {
        const MelFilterBank bank{ computeMelFilterBank(NFFT, sampleRate, filterCount) };
        std::vector<float> flatSpectrum(bank.getBinCount(), 1.F);

        for (std::size_t m{}; m < bank.getFilterCount(); ++m)
        {
            const float energy{ bank.computeEnergy(m, flatSpectrum) };
            EXPECT_GT(energy, 0.F) << "Filter " << m << " has zero energy for flat spectrum";
        }
    }
    TEST(MelFilterBank, zeroFilterCount)
    {
        const MelFilterBank bank{ computeMelFilterBank(NFFT, sampleRate, 0) };

        EXPECT_EQ(bank.getFilterCount(), 0U);
        EXPECT_EQ(bank.getBinCount(), NFFT / 2 + 1);
    }

    TEST(MelFilterBank, computeEnergyRejectsInvalidInputSize)
    {
        const MelFilterBank bank{ computeMelFilterBank(NFFT, sampleRate, filterCount) };
        std::vector<float> invalidInput(bank.getBinCount() - 1, 1.F);

        EXPECT_THROW(bank.computeEnergy(0, invalidInput), Exception);
    }

    TEST(MelFilterBank, zeroSpectrum)
    {
        const MelFilterBank bank{ computeMelFilterBank(NFFT, sampleRate, filterCount) };
        std::vector<float> zeroSpectrum(bank.getBinCount(), 0.F);

        for (std::size_t m{}; m < bank.getFilterCount(); ++m)
        {
            const float energy{ bank.computeEnergy(m, zeroSpectrum) };
            EXPECT_FLOAT_EQ(energy, 0.F) << "Filter " << m << " should have zero energy for zero spectrum";
        }
    }

    TEST(MelFilterBank, largeSpectrumValues)
    {
        const MelFilterBank bank{ computeMelFilterBank(NFFT, sampleRate, filterCount) };
        // Weights sum to less than 1 per filter: no overflow risk at max/2
        const float largeValue{ std::numeric_limits<float>::max() / 2.F };
        std::vector<float> largeSpectrum(bank.getBinCount(), largeValue);

        for (std::size_t m{}; m < bank.getFilterCount(); ++m)
        {
            const float energy{ bank.computeEnergy(m, largeSpectrum) };
            EXPECT_GT(energy, 0.F) << "Filter " << m << " energy is not positive for large spectrum";
        }
    }
} // namespace lms::audio::features::tests