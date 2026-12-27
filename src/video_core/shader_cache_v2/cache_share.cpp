// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <set>
#include <utility>

#include "common/fs/file.h"
#include "common/fs/file_lock.h"
#include "video_core/pipeline_cache_files.h"
#include "video_core/shader_cache_v2/cache_share.h"

namespace VideoCommon::ShaderCacheV2 {

namespace {

namespace fs = std::filesystem;

using Known = std::set<std::pair<RecordKind, u64>>;

/// Whether the log can be used, or why not: empty, cut short by an upload still in progress, or
/// another build's format
WriteResult Usable(const LogFile& log) {
    return log.parsed.header == HeaderStatus::Valid || log.parsed.header == HeaderStatus::Empty
               ? WriteResult::Written
               : WriteResult::OtherVersion;
}

/// Encodes the records of `source` that are not known yet, and returns how many those were.
u64 EncodeMissing(std::vector<u8>& bytes, const LogFile& source, Known& known) {
    u64 added = 0;
    for (const LogRecord& record : source.parsed.live) {
        // Whether this PC has taken in its own older cache files is its own business.
        if (record.kind != RecordKind::Migrated &&
            known.emplace(record.kind, record.key).second) {
            EncodeRecord(bytes, record.kind, record.key, record.payload, record.flags);
            ++added;
        }
    }
    return added;
}

/// Writes the file beside its place and renames it there.
WriteResult WriteWhole(const fs::path& file, std::span<const u8> bytes) {
    const fs::path part = fs::path{file}.concat(".part");
    std::error_code ec;
    {
        const Common::FS::IOFile out{part, Common::FS::FileAccessMode::Write,
                                     Common::FS::FileType::BinaryFile};
        if (!out.IsOpen() || out.WriteSpan(bytes) != bytes.size() || !out.Flush()) {
            fs::remove(part, ec);
            return WriteResult::Failed;
        }
    }
    fs::rename(part, file, ec);
    if (ec) {
        fs::remove(part, ec);
        return WriteResult::Failed;
    }
    return WriteResult::Written;
}

} // namespace

ShareResult AddMissingRecords(const fs::path& into, std::span<const fs::path> from,
                              const WriteGuard& guard) {
    ShareResult result;
    std::vector<LogFile> sources;
    for (const fs::path& file : from) {
        LogFile source = ReadLogFile(file);
        if (const auto usable = Usable(source); usable != WriteResult::Written) {
            result.status = usable;
        } else if (source.parsed.header == HeaderStatus::Valid) {
            sources.push_back(std::move(source));
        }
    }
    if (sources.empty()) {
        return result;
    }

    const auto merge = [&] {
        std::error_code ec;
        fs::create_directories(into.parent_path(), ec);
        const Common::FS::FileLock lock{PipelineCacheLockPath(into)};
        if (!lock.Held()) {
            result.status = WriteResult::Busy;
            return;
        }
        const LogFile target = ReadLogFile(into);
        if (target.parsed.header == HeaderStatus::OtherVersion) {
            result.status = WriteResult::OtherVersion;
            return;
        }
        const auto header = EncodeFileHeader(
            target.parsed.created_unix != 0 ? target.parsed.created_unix : UnixNow());
        std::vector<u8> bytes(header.begin(), header.end());
        Known known;
        for (const LogRecord& record : target.parsed.live) {
            known.emplace(record.kind, record.key);
            EncodeRecord(bytes, record.kind, record.key, record.payload, record.flags);
        }
        u64 added = 0;
        for (const LogFile& source : sources) {
            added += EncodeMissing(bytes, source, known);
        }
        if (added == 0) {
            return;
        }
        if (const auto written = WriteWhole(into, bytes); written != WriteResult::Written) {
            result.status = written;
            return;
        }
        result.added = added;
    };
    if (!guard) {
        merge();
    } else if (!guard(merge)) {
        result.status = WriteResult::Busy;
    }
    return result;
}

ShareResult AddMissingRecords(const fs::path& into, const fs::path& from) {
    return AddMissingRecords(into, std::span{&from, 1});
}

std::vector<fs::path> SharedCacheFiles(const fs::path& whole, const fs::path& pieces) {
    std::vector<fs::path> files;
    std::error_code ec;
    for (auto it = fs::directory_iterator(pieces, ec); !ec && it != fs::directory_iterator();
         it.increment(ec)) {
        if (it->path().extension() == ".bin") {
            files.push_back(it->path());
        }
    }
    std::ranges::sort(files);
    if (fs::exists(whole, ec)) {
        files.insert(files.begin(), whole);
    }
    return files;
}

ShareResult SendMissingRecords(const fs::path& whole, const fs::path& pieces,
                               const std::string& name, const fs::path& local) {
    const LogFile mine = ReadLogFile(local);
    if (mine.parsed.header != HeaderStatus::Valid) {
        return {Usable(mine)};
    }
    const std::vector<fs::path> shared = SharedCacheFiles(whole, pieces);
    Known known;
    u64 size_of_pieces = 0;
    std::error_code ec;
    for (const fs::path& file : shared) {
        const LogFile log = ReadLogFile(file);
        if (const auto usable = Usable(log); usable != WriteResult::Written) {
            // Still arriving from another PC, perhaps. Its records would be sent a second time.
            return {usable};
        }
        for (const LogRecord& record : log.parsed.live) {
            known.emplace(record.kind, record.key);
        }
        size_of_pieces += file == whole ? 0 : fs::file_size(file, ec);
    }

    const auto header = EncodeFileHeader(UnixNow());
    std::vector<u8> bytes(header.begin(), header.end());
    ShareResult result{.added = EncodeMissing(bytes, mine, known)};
    if (result.added == 0) {
        return result;
    }

    const bool has_whole = !shared.empty() && shared.front() == whole;
    const std::size_t count = shared.size() - (has_whole ? 1 : 0) + 1;
    const u64 size_of_whole = has_whole ? fs::file_size(whole, ec) : 0;
    if (!has_whole || count >= MostPieces ||
        (count >= ManyPieces && size_of_pieces + bytes.size() >= size_of_whole / 4)) {
        std::vector<fs::path> all{shared};
        if (has_whole) {
            all.erase(all.begin());
        }
        all.push_back(local);
        const auto merged = AddMissingRecords(whole, all);
        if (merged.status != WriteResult::Written) {
            return {merged.status};
        }
        all.pop_back();
        for (const fs::path& piece : all) {
            fs::remove(piece, ec);
        }
        return result;
    }
    fs::create_directories(pieces, ec);
    result.status = WriteWhole(pieces / fs::path(std::u8string(name.begin(), name.end())), bytes);
    if (result.status != WriteResult::Written) {
        result.added = 0;
    }
    return result;
}

} // namespace VideoCommon::ShaderCacheV2
