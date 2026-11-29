#pragma once
#include "state.hpp"
#include <archive.h>
#include <archive_entry.h>
#include <cassert>
#include <string>
#include <utility>
#include <vector>

// 모델 ZIP 을 시험마다 손으로 만든다 — 실제 모델 파일은 공개 레포에 넣지 않는다
inline void writeZip(const studio::fs::path& file,const std::vector<std::pair<std::string,std::string>>& entries) {
    auto* archive=archive_write_new(); archive_write_set_format_zip(archive); assert(archive_write_open_filename(archive,file.string().c_str())==ARCHIVE_OK);
    for (const auto& [name,content]:entries) {
        auto* entry=archive_entry_new(); archive_entry_set_pathname(entry,name.c_str()); archive_entry_set_filetype(entry,AE_IFREG); archive_entry_set_perm(entry,0644); archive_entry_set_size(entry,content.size());
        assert(archive_write_header(archive,entry)==ARCHIVE_OK); assert(archive_write_data(archive,content.data(),content.size())==static_cast<la_ssize_t>(content.size())); archive_entry_free(entry);
    }
    archive_write_close(archive); archive_write_free(archive);
}
