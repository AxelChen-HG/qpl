/*******************************************************************************
 * Copyright (C) 2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 ******************************************************************************/

#include <array>
#include <cstdint>
#include <set>
#include <vector>

#include "operation_test.hpp"
#include "ta_ll_common.hpp"
#include "test_hw_dispatcher.hpp"
#include "util.hpp"

namespace qpl::test {

class CompressionNumaIdTest : public JobFixture {
protected:
    static auto MakeSource(uint32_t source_size) -> std::vector<uint8_t> {
        std::vector<uint8_t> source(source_size);
        for (uint32_t index = 0U; index < source_size; ++index) {
            source[index] = static_cast<uint8_t>((index * 31U + index / 97U) & 0xFFU);
        }
        return source;
    }

    void RunRoundTrip(int32_t numa_id, uint32_t mode_flags) {
        constexpr uint32_t source_size = 64U * 1024U;

        auto                 source = MakeSource(source_size);
        std::vector<uint8_t> compressed(qpl_get_safe_deflate_compression_buffer_size(source_size));
        std::vector<uint8_t> decompressed(source_size);

        job_ptr->op            = qpl_op_compress;
        job_ptr->flags         = QPL_FLAG_FIRST | QPL_FLAG_LAST | mode_flags;
        job_ptr->level         = qpl_default_level;
        job_ptr->numa_id       = numa_id;
        job_ptr->next_in_ptr   = source.data();
        job_ptr->available_in  = static_cast<uint32_t>(source.size());
        job_ptr->next_out_ptr  = compressed.data();
        job_ptr->available_out = static_cast<uint32_t>(compressed.size());

        ASSERT_EQ(QPL_STS_OK, qpl_execute_job(job_ptr));

        const uint32_t compressed_size = job_ptr->total_out;

        job_ptr->op            = qpl_op_decompress;
        job_ptr->flags = QPL_FLAG_FIRST | QPL_FLAG_LAST |
                         (mode_flags & (QPL_FLAG_GZIP_MODE | QPL_FLAG_ZLIB_MODE));
        job_ptr->numa_id = numa_id;
        job_ptr->next_in_ptr   = compressed.data();
        job_ptr->available_in  = compressed_size;
        job_ptr->next_out_ptr  = decompressed.data();
        job_ptr->available_out = static_cast<uint32_t>(decompressed.size());

        ASSERT_EQ(QPL_STS_OK, qpl_execute_job(job_ptr));
        ASSERT_EQ(source.size(), job_ptr->total_out);
        ASSERT_EQ(source, decompressed);
    }

    void RunMultiChunkRoundTrip(int32_t numa_id) {
        constexpr uint32_t chunk_size  = 64U * 1024U;
        constexpr uint32_t source_size = 2U * chunk_size;

        auto                 source = MakeSource(source_size);
        std::vector<uint8_t> compressed(qpl_get_safe_deflate_compression_buffer_size(source_size));
        std::vector<uint8_t> decompressed(source_size);

        job_ptr->op            = qpl_op_compress;
        job_ptr->flags         = QPL_FLAG_FIRST | QPL_FLAG_DYNAMIC_HUFFMAN;
        job_ptr->level         = qpl_default_level;
        job_ptr->numa_id       = numa_id;
        job_ptr->next_in_ptr   = source.data();
        job_ptr->available_in  = chunk_size;
        job_ptr->next_out_ptr  = compressed.data();
        job_ptr->available_out = static_cast<uint32_t>(compressed.size());

        ASSERT_EQ(QPL_STS_OK, qpl_execute_job(job_ptr));

        job_ptr->flags        = QPL_FLAG_LAST | QPL_FLAG_DYNAMIC_HUFFMAN;
        job_ptr->available_in = chunk_size;

        ASSERT_EQ(QPL_STS_OK, qpl_execute_job(job_ptr));

        const uint32_t compressed_size = job_ptr->total_out;

        job_ptr->op            = qpl_op_decompress;
        job_ptr->flags         = QPL_FLAG_FIRST | QPL_FLAG_LAST;
        job_ptr->numa_id       = numa_id;
        job_ptr->next_in_ptr   = compressed.data();
        job_ptr->available_in  = compressed_size;
        job_ptr->next_out_ptr  = decompressed.data();
        job_ptr->available_out = static_cast<uint32_t>(decompressed.size());

        ASSERT_EQ(QPL_STS_OK, qpl_execute_job(job_ptr));
        ASSERT_EQ(source.size(), job_ptr->total_out);
        ASSERT_EQ(source, decompressed);
    }
};

QPL_LOW_LEVEL_API_ALGORITHMIC_TEST_F(compression_numa_id, user_selected_device_round_trip, CompressionNumaIdTest) {
    QPL_SKIP_TEST_FOR(qpl_path_software);
    QPL_SKIP_TEST_FOR(qpl_path_auto);

    constexpr std::array<uint32_t, 6U> test_modes = {
            0U,
            QPL_FLAG_GZIP_MODE,
            QPL_FLAG_ZLIB_MODE,
            QPL_FLAG_DYNAMIC_HUFFMAN,
            QPL_FLAG_DYNAMIC_HUFFMAN | QPL_FLAG_GZIP_MODE,
            QPL_FLAG_DYNAMIC_HUFFMAN | QPL_FLAG_ZLIB_MODE};

    for (const auto mode_flags : test_modes) {
        SCOPED_TRACE(testing::Message() << "mode flags: " << mode_flags);
        RunRoundTrip(QPL_DEVICE_NUMA_ID_ANY, mode_flags);
    }
    RunMultiChunkRoundTrip(QPL_DEVICE_NUMA_ID_ANY);

#if defined(__linux__)
    std::set<int32_t> device_numa_ids;
    for (const auto& device : hw_dispatcher::get_instance()) {
        if (device.size() > 0U && device.numa_id() != static_cast<uint64_t>(-1)) {
            device_numa_ids.insert(static_cast<int32_t>(device.numa_id()));
        }
    }

    for (const auto numa_id : device_numa_ids) {
        SCOPED_TRACE(testing::Message() << "NUMA ID: " << numa_id);
        RunRoundTrip(numa_id, QPL_FLAG_DYNAMIC_HUFFMAN);
        RunMultiChunkRoundTrip(numa_id);
    }
#endif
}

} // namespace qpl::test
