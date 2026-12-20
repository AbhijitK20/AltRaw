//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "app/mount_change_apply.hpp"

#include <chrono>
#include <cstddef>
#include <ctime>
#include <format>
#include <memory>
#include <stdexcept>

#include "app/mount_tree.hpp"
#include "image/image.hpp"
#include "utils/clock/time_provider.hpp"

namespace altraw {

auto MountParentDirectory(const std::wstring& relative_path) -> std::wstring {
  const auto separator = relative_path.rfind(L'/');
  return separator == std::wstring::npos ? std::wstring{} : relative_path.substr(0, separator);
}

auto MountLastName(const std::wstring& relative_path) -> std::wstring {
  const auto separator = relative_path.rfind(L'/');
  return separator == std::wstring::npos ? relative_path : relative_path.substr(separator + 1);
}

auto MountPathBelowRoot(const std::filesystem::path& root, const std::wstring& relative_path)
    -> std::filesystem::path {
  std::filesystem::path path = root;
  if (relative_path.empty()) {
    return path;
  }
  std::size_t begin = 0;
  while (true) {
    const auto separator = relative_path.find(L'/', begin);
    path /= relative_path.substr(
        begin, separator == std::wstring::npos ? std::wstring::npos : separator - begin);
    if (separator == std::wstring::npos) {
      return path;
    }
    begin = separator + 1;
  }
}

auto PresentSourceRecord(sl_element_id_t element_id, const MountScanSourceValues& values)
    -> SourceFileRecord {
  SourceFileRecord record;
  record.element_id          = element_id;
  record.byte_size           = values.byte_size;
  record.modified_ns         = values.modified_ns;
  record.fingerprint         = values.fingerprint.hash;
  record.fingerprint_version = values.fingerprint.version;
  record.state               = SourceFileState::kPresent;
  return record;
}

void RequireMountTreeSynced(const SyncResult& sync) {
  if (!sync.success_) {
    throw std::runtime_error("MountService: the sleeve tree was not written: " + sync.message_);
  }
}

void WriteMountImageLocations(ImagePoolService&            image_pool_service,
                              const std::filesystem::path& root,
                              const std::vector<std::pair<image_id_t, std::wstring>>& locations) {
  if (locations.empty()) {
    return;
  }
  for (const auto& [image_id, relative_path] : locations) {
    auto path = MountPathBelowRoot(root, relative_path);
    auto name = MountLastName(relative_path);
    image_pool_service.Write_NoSync<void>(image_id,
                                          [&path, &name](const std::shared_ptr<Image>& image) {
                                            image->image_path_ = path;
                                            image->image_name_ = name;
                                          });
  }
  const auto status = image_pool_service.SyncWithStorage();
  if (!status.failed_images_.empty()) {
    const auto& failure = status.failed_images_.front();
    throw std::runtime_error(std::format("MountService: the Image row {} was not written: {}",
                                         failure.image_id_, failure.message_));
  }
}

void ApplyMountChanges(MountStore& mounts, SleeveServiceImpl& sleeve_service,
                       ImagePoolService& image_pool_service, const MountRootRecord& mount,
                       const MountScanChangeList& changes, const MountApplyRecords& records) {
  MountTreeChanges tree_changes;
  tree_changes.mount_id       = mount.id;
  tree_changes.root_folder_id = mount.root_folder_id;
  tree_changes.folders_to_add = changes.folders_to_add;
  for (const auto& folder : changes.folders_to_remove) {
    tree_changes.folders_to_remove.push_back(folder.relative_path);
  }
  const auto place = [&tree_changes](sl_element_id_t file_id, const std::wstring& path) {
    tree_changes.placements.push_back(
        MountTreeFilePlacement{file_id, MountParentDirectory(path), MountLastName(path)});
  };
  for (const auto& move : changes.moved) {
    place(move.element_id, move.relative_path);
  }
  for (const auto& adoption : changes.adopted) {
    place(adoption.element_id, adoption.relative_path);
  }
  for (const auto& returned : changes.returned) {
    place(returned.element_id, returned.relative_path);
  }
  if (!tree_changes.folders_to_add.empty() || !tree_changes.placements.empty() ||
      !tree_changes.folders_to_remove.empty()) {
    RequireMountTreeSynced(sleeve_service.ApplyMountTreeChanges(tree_changes));
  }

  std::vector<std::pair<image_id_t, std::wstring>> locations;
  for (const auto& move : changes.moved) {
    locations.emplace_back(records.files.at(move.element_id).image_id, move.relative_path);
  }
  for (const auto& adoption : changes.adopted) {
    locations.emplace_back(records.ordinary_images.at(adoption.element_id), adoption.relative_path);
  }
  WriteMountImageLocations(image_pool_service, mount.root_path, locations);

  std::vector<SourceFileRecord> sources;
  for (const auto& update : changes.changed_in_place) {
    sources.push_back(PresentSourceRecord(update.element_id, update.values));
  }
  for (const auto& update : changes.returned) {
    sources.push_back(PresentSourceRecord(update.element_id, update.values));
  }
  for (const auto& update : changes.adopted) {
    sources.push_back(PresentSourceRecord(update.element_id, update.values));
  }
  for (const auto& move : changes.moved) {
    sources.push_back(PresentSourceRecord(move.element_id, move.values));
  }
  const auto missing_since = std::chrono::system_clock::to_time_t(TimeProvider::Now());
  for (const auto& missing : changes.missing) {
    auto record          = records.files.at(missing.element_id).source;
    record.state         = SourceFileState::kMissing;
    record.missing_since = missing_since;
    sources.push_back(std::move(record));
  }
  mounts.UpsertSourceFiles(sources);
}

}  // namespace altraw
