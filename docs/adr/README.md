# Architecture Decision Records

Each ADR records one decision that is expensive to rediscover: what was decided,
and why the alternatives were rejected. ADRs are immutable once written — a
decision that changes gets a new ADR that supersedes, revises, or amends the
old one, and the "Supersedes / revised by" column below records those links.

New ADRs take the next unused number (`00NN-kebab-case-title.md`) regardless of
topic. Numbers are identifiers, not an ordering, so an ADR that continues an
earlier series does not need to sit next to it.

## SciVis Studio projects and datasets

Project layout, dataset ownership, and file-animation persistence for the
[SciVis Studio](../../src/apps/interactive/scivisStudio/CONTEXT.md) application.

| ADR | Decision | Supersedes / revised by |
| --- | --- | --- |
| [0001](0001-anchor-file-animation-paths-to-dataset-file.md) | Anchor file-animation paths to the Dataset Archive | **Superseded by [0007](0007-treat-file-animation-paths-as-opaque.md)** |
| [0002](0002-use-human-readable-dataset-filenames.md) | Use human-readable dataset filenames | |
| [0003](0003-delegate-file-animation-io-to-vsr.md) | Delegate file-animation I/O to VSR | Partly revised by [0013](0013-externalize-file-animation-source-lists.md) |
| [0004](0004-make-dataset-files-authoritative.md) | Make dataset files authoritative | Partly revised by [0012](0012-treat-dataset-residency-as-project-state.md), [0013](0013-externalize-file-animation-source-lists.md) |
| [0005](0005-keep-the-dataset-directory-flat.md) | Keep the dataset directory flat | Partly revised by [0013](0013-externalize-file-animation-source-lists.md) |
| [0006](0006-migrate-embedded-datasets-on-save.md) | Migrate embedded datasets on explicit save | |
| [0007](0007-treat-file-animation-paths-as-opaque.md) | Treat file-animation paths as opaque VSR state | Supersedes [0001](0001-anchor-file-animation-paths-to-dataset-file.md); narrowly revised by [0013](0013-externalize-file-animation-source-lists.md) |
| [0008](0008-give-each-dataset-an-independent-object-closure.md) | Give each dataset an independent object closure | |
| [0009](0009-give-each-dataset-its-bound-animations.md) | Give each dataset its bound animations | |
| [0010](0010-decompose-studio-project-scene-state.md) | Decompose SciVis Studio project scene state into owned archives | |
| [0012](0012-treat-dataset-residency-as-project-state.md) | Treat dataset residency as project state, not shot intent | Revises [0004](0004-make-dataset-files-authoritative.md) |
| [0013](0013-externalize-file-animation-source-lists.md) | Externalize file-animation source lists into sibling Source List Files | Revises [0003](0003-delegate-file-animation-io-to-vsr.md), [0004](0004-make-dataset-files-authoritative.md), [0005](0005-keep-the-dataset-directory-flat.md), [0007](0007-treat-file-animation-paths-as-opaque.md) |
| [0023](0023-allow-declared-file-animation-datasets.md) | Allow declared file-animation datasets | |

## SciVis Studio client-server split

The split of SciVis Studio into a project-owning server and a thin UI client.
Design doc: [`scivis-studio-client-server.md`](../scivis-studio-client-server.md);
wire vocabulary:
[SciVis Studio Remote](../../src/apps/interactive/scivisStudioRemote/CONTEXT.md).

| ADR | Decision | Supersedes / revised by |
| --- | --- | --- |
| [0028](0028-split-scivis-studio-into-a-project-owning-server-and-a-thin-client.md) | Split SciVis Studio into a project-owning server and a thin client | |
| [0029](0029-mint-all-scene-object-identity-on-the-server.md) | Mint all scene-object identity on the server | |
| [0030](0030-split-authority-between-round-tripped-structure-and-optimistic-parameters.md) | Split authority between round-tripped structure and optimistic parameters | Amended by [0036](0036-sync-object-metadata-on-the-optimistic-edit-path.md) |
| [0031](0031-keep-all-files-server-side-with-no-wire-file-transfer.md) | Keep all files server-side with no wire file transfer | |
| [0032](0032-run-every-long-operation-as-a-server-task.md) | Run every long operation as a Server Task | |
| [0033](0033-give-studio-its-own-message-set.md) | Give Studio its own message set | |
| [0034](0034-confirm-mutations-with-a-whole-project-snapshot.md) | Confirm mutations with a whole-project snapshot | |
| [0035](0035-carry-in-motion-time-in-the-frame-header.md) | Carry in-motion time in the frame header | |
| [0036](0036-sync-object-metadata-on-the-optimistic-edit-path.md) | Sync object metadata on the optimistic edit path | Amends [0030](0030-split-authority-between-round-tripped-structure-and-optimistic-parameters.md); clarified by [0038](0038-separate-color-maps-from-transfer-functions.md) |
| [0037](0037-give-every-transfer-function-volume-a-color-array.md) | Give every transfer-function Volume a color Array | |
| [0038](0038-separate-color-maps-from-transfer-functions.md) | Separate Color Maps from Transfer Functions | |

## VSR Core data trees

Addressing and change notification for `vsr::core::DataTree`, and the
boundary between its in-memory and serialized forms.

| ADR | Decision | Supersedes / revised by |
| --- | --- | --- |
| [0025](0025-address-anonymous-data-nodes-by-ordinal.md) | Address anonymous Data Nodes by ordinal, not by name | |
| [0026](0026-keep-the-data-tree-file-format-unchanged.md) | Keep the Data Tree file format unchanged when introducing Data Paths | |
| [0027](0027-serialize-a-data-node-as-the-tree-it-roots.md) | Serialize a Data Node as the tree it roots | Extends [0026](0026-keep-the-data-tree-file-format-unchanged.md) |
| [0039](0039-give-the-data-tree-a-text-encoding.md) | Give the Data Tree a Text Encoding as a peer of the binary one | Extends [0026](0026-keep-the-data-tree-file-format-unchanged.md), [0027](0027-serialize-a-data-node-as-the-tree-it-roots.md) |

See [`src/vsr/core/CONTEXT.md`](../../src/vsr/core/CONTEXT.md) for the
resulting vocabulary.

## Application-owned state

What an application remembers between runs, and where it keeps it.

| ADR | Decision | Supersedes / revised by |
| --- | --- | --- |
| [0040](0040-keep-ui-state-per-application-not-per-document.md) | Keep UI State per application, not per document | |
| [0041](0041-name-the-user-config-directory-after-vela.md) | Name the User Config Directory after Vela, not VSR | |
| [0042](0042-export-miniscene-in-the-form-haystack-consumes.md) | Export miniScene in the form hayStack consumes | |
| [0043](0043-import-miniscene-as-haystack-renders-it.md) | Import miniScene as hayStack renders it | |

See [`src/vsr/app/CONTEXT.md`](../../src/vsr/app/CONTEXT.md) for the
resulting vocabulary.

## VSR I/O vocabulary

| ADR | Decision | Supersedes / revised by |
| --- | --- | --- |
| [0011](0011-distinguish-archives-imports-and-dumps.md) | Distinguish Archives, foreign conversion, and application dumps | |
| [0024](0024-read-pre-rename-tsd-file-identifiers.md) | Read pre-rename TSD file identifiers, but never write them | |
| [0052](0052-import-anari-captures-directly-with-vela-s-own-reader.md) | Import ANARI Captures directly, with Vela's own reader | |

See [`src/vsr/io/CONTEXT.md`](../../src/vsr/io/CONTEXT.md) for the resulting
vocabulary and [`vsr-io-archive-refactor.md`](../vsr-io-archive-refactor.md)
for the proposed source reorganization that follows from it.

## Scene graph

| ADR | Decision | Supersedes / revised by |
| --- | --- | --- |
| [0053](0053-place-cameras-with-camera-nodes-and-view-through-them-per-viewport.md) | Place cameras with Camera Nodes, and view through them per viewport | |

See [`src/vsr/scene/CONTEXT.md`](../../src/vsr/scene/CONTEXT.md) for the
resulting vocabulary.

## Image import

| ADR | Decision | Supersedes / revised by |
| --- | --- | --- |
| [0014](0014-store-images-in-anari-orientation.md) | Store images in ANARI orientation | |
| [0044](0044-keep-decoded-texels-at-the-files-bit-depth.md) | Keep decoded texels at the file's bit depth | |
| [0049](0049-share-cached-images-by-decoded-content.md) | Share cached images by decoded content | Amends [0047](0047-share-repeated-usd-objects-by-content.md) |
| [0050](0050-pack-udim-tile-sets-into-one-image.md) | Pack UDIM tile sets into one image | Amends [0019](0019-report-udim-tile-sets-as-unsupported.md) |

Background and the full audit behind this decision:
[`vsr-io-image-import.md`](../vsr-io-image-import.md).

## Rendering pipeline

| ADR | Decision | Supersedes / revised by |
| --- | --- | --- |
| [0028](0028-give-image-pipelines-a-single-source-and-pick-outside-them.md) | Give Image Pipelines a single source, and pick outside them | |
| [0048](0048-reuse-anari-groups-for-identical-placements.md) | Reuse one ANARI Group for placements of the same objects | |
| [0051](0051-align-and-pad-host-array-memory.md) | Align and pad host Array memory so devices can share it | |

See [`src/vsr/rendering/CONTEXT.md`](../../src/vsr/rendering/CONTEXT.md) for
the resulting vocabulary.

## USD import

| ADR | Decision | Supersedes / revised by |
| --- | --- | --- |
| [0015](0015-import-usd-through-a-hydra-scene-index.md) | Import USD through a Hydra scene index | Extended by [0021](0021-share-one-usd-stage-session-across-import-and-animation.md) |
| [0016](0016-bake-prototype-internal-transforms.md) | Bake prototype-internal transforms when importing instanced USD content | |
| [0017](0017-deviate-from-usdview-defaults-for-purpose-and-subdivision.md) | Deviate from usdview defaults for purpose and subdivision | |
| [0018](0018-let-imported-scenes-retain-an-open-usd-stage.md) | Let imported scenes retain an open UsdStage | Amended by [0021](0021-share-one-usd-stage-session-across-import-and-animation.md) |
| [0019](0019-report-udim-tile-sets-as-unsupported.md) | Report UDIM tile sets as unsupported rather than approximate them | Amended by [0050](0050-pack-udim-tile-sets-into-one-image.md) for image samplers |
| [0020](0020-bind-mesh-attributes-per-surface.md) | Bind mesh attributes per Surface, not once per mesh | |
| [0021](0021-share-one-usd-stage-session-across-import-and-animation.md) | Share one USD Stage Session across an import and its animations | Extends [0015](0015-import-usd-through-a-hydra-scene-index.md); amends [0018](0018-let-imported-scenes-retain-an-open-usd-stage.md); amended by [0045](0045-key-stage-sessions-by-file-and-variant-selections.md) |
| [0022](0022-refill-captured-arrays-rather-than-re-running-conversion.md) | Re-fill captured Arrays rather than re-running conversion per frame | |
| [0045](0045-key-stage-sessions-by-file-and-variant-selections.md) | Key Stage Sessions by file and Variant Selections | Amends [0021](0021-share-one-usd-stage-session-across-import-and-animation.md) |
| [0046](0046-share-geometry-arrays-by-content-within-an-import.md) | Share geometry Arrays by content within an import | Extended by [0047](0047-share-repeated-usd-objects-by-content.md) |
| [0047](0047-share-repeated-usd-objects-by-content.md) | Share repeated USD objects by content, by default | Extends [0046](0046-share-geometry-arrays-by-content-within-an-import.md); amended by [0049](0049-share-cached-images-by-decoded-content.md) |

Known limitations of the USD/MaterialX path that are not decisions:
[`usd-materialx-known-gaps.md`](../usd-materialx-known-gaps.md).
