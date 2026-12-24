// SPDX-License-Identifier: GPL-3.0-or-later

#include <set>
#include <utility>

#include "common/fs/file.h"
#include "common/fs/file_lock.h"
#include "video_core/pipeline_cache_files.h"
#include "video_core/shader_cache_v2/cache_share.h"

namespace VideoCommon::ShaderCacheV2 {

ShareResult AddMissingRecords(const std::filesystem::path& into,
                              const std::filesystem::path& from) {
    const LogFile source = ReadLogFile(from);
    if (source.parsed.header != HeaderStatus::Valid) {
        // Empty, cut short by an upload still in progress, or another build's format
        return {source.parsed.header == HeaderStatus::Empty ? WriteResult::Written
                                                            : WriteResult::OtherVersion};
    }
    std::error_code ec;
    std::filesystem::create_directories(into.parent_path(), ec);
    const Common::FS::FileLock lock{PipelineCacheLockPath(into)};
    if (!lock.Held()) {
        return {WriteResult::Busy};
    }
    const LogFile target = ReadLogFile(into);
    if (target.parsed.header == HeaderStatus::OtherVersion) {
        return {WriteResult::OtherVersion};
    }
    std::set<std::pair<RecordKind, u64>> known;
    for (const LogRecord& record : target.parsed.live) {
        known.emplace(record.kind, record.key);
    }

    const auto header = EncodeFileHeader(
        target.parsed.created_unix != 0 ? target.parsed.created_unix : UnixNow());
    std::vector<u8> bytes(header.begin(), header.end());
    for (const LogRecord& record : target.parsed.live) {
        EncodeRecord(bytes, record.kind, record.key, record.payload, record.flags);
    }
    ShareResult result;
    for (const LogRecord& record : source.parsed.live) {
        // Whether this PC has taken in its own older cache files is its own business.
        if (record.kind != RecordKind::Migrated && !known.contains({record.kind, record.key})) {
            EncodeRecord(bytes, record.kind, record.key, record.payload, record.flags);
            ++result.added;
        }
    }
    if (result.added == 0) {
        return result;
    }

    const std::filesystem::path part = std::filesystem::path{into}.concat(".part");
    {
        const Common::FS::IOFile file{part, Common::FS::FileAccessMode::Write,
                                      Common::FS::FileType::BinaryFile};
        if (!file.IsOpen() || file.WriteSpan(std::span<const u8>{bytes}) != bytes.size() ||
            !file.Flush()) {
            return {WriteResult::Failed};
        }
    }
    std::filesystem::rename(part, into, ec);
    if (ec) {
        std::filesystem::remove(part, ec);
        return {WriteResult::Failed};
    }
    return result;
}

} // namespace VideoCommon::ShaderCacheV2
