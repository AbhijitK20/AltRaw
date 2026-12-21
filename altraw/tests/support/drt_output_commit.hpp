//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <gtest/gtest.h>

#include <utility>

#include "app/pipeline_service.hpp"
#include "edit/graph/drt_node_model.hpp"
#include "edit/history/commit_graph.hpp"
#include "edit/history/edit_commit.hpp"
#include "edit/history/pipeline_edit_batch.hpp"
#include "json.hpp"
#include "type/type.hpp"

namespace altraw::test {

/// Write the `odt` value @p value over the stored one of the DRT node of @p element_id, with one
/// commit on its stored history, as the editor "odt" field does. A key that @p value does not
/// have keeps the stored value. Example: `{{"encoding_space", "rec2020"},
/// {"encoding_eotf", "st2084"}}` gives the committed document PQ output.
inline void CommitDrtOutputValue(PipelineMgmtService& pipelines, sl_element_id_t element_id,
                                 const nlohmann::json& value) {
  auto        base    = pipelines.LoadHistorySnapshot(element_id);
  const auto  current = pipelines.AcquireCommittedSnapshot(element_id);
  const auto* drt     = current->Document().Drt();
  ASSERT_NE(drt, nullptr);
  nlohmann::json before = drt->Params().OutputTransformJson();
  nlohmann::json after  = before;
  after.update(value);

  PipelineEditBatch  batch;
  SetParameterChange change;
  change.target.owner_kind = PipelineParameterOwnerKind::DrtPost;
  change.target.node_id    = drt->Id();
  change.target.field_key  = "odt";
  change.before_value      = std::move(before);
  change.after_value       = std::move(after);
  change.before_enabled    = true;
  change.after_enabled     = true;
  batch.operation_kind     = PipelineEditOperationKind::SetParameter;
  batch.presentation_key   = "history.operation.set_parameter";
  batch.changes.push_back(std::move(change));

  CommitGraph graph  = *base.graph_;
  auto        commit = EditCommit::MakePipelineEdit(graph.GetRootId(),
                                                    graph.GetActiveVersionRef().head_commit_hash, batch);
  const auto  head   = commit.GetCommitHash();
  ASSERT_TRUE(graph.InsertCommit(std::move(commit)));
  graph.MoveWorkingHead(graph.GetActiveVersionId(), head);
  ASSERT_NE(pipelines.PersistHistory(base, graph), nullptr);
}

}  // namespace altraw::test
