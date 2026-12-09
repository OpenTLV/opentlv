# Production coverage gates

CI measures Core, IO and Document on Ubuntu 24.04 x86-64 with GCC, G++,
and gcov 13.3.0. It builds the production libraries at `-O0` with coverage
counters. The Core, IO, Document and integration GoogleTest suites link those
libraries. CTest runs the cases sequentially against one set of counters. The
gate requires every production `.c` file under
`src/`, including newly added files, plus `src/core/internal/fixed.h`,
`src/core/internal/validation.h`, `src/io/internal/diagnostic.h` and
`src/document/internal/storage.h`.
A missing source or an additional instrumented header under `src/` fails the
scope check. Test code and GoogleTest are outside the measured sources.

The Document storage tests reach private nodes through a C99 fixture in
`tests/document/`, which compiles the storage helpers with coverage counters.
Its own lines are test code. Its copy of the storage header is measured like
the library's.

Each compiled copy of a repeated source contributes its own executable lines
and branch outcomes to the per-file totals. For example, both the reader and
writer copies of the diagnostic header must exercise both outcomes of its
null check. Missed locations in repeated sources include the object profile
path so the report identifies which copy needs attention.

The gate requires **100% of reachable executable lines, 100% of reachable
branch outcomes, and 100% of public functions mapped to passing behavioral
tests**. The report lists raw per-file and total counts and identifies every
missed line and branch by location. A new gap fails the run. An exclusion
that disappears also fails and requires review. CI compares the reports from
two fresh builds byte for byte and publishes them in the `coverage-reports`
artifact. See the [commands for reproducing the report](testing.md#coverage).

## Reviewed gaps

Branch indices below are zero-based within the source line in gcov JSON.

| File | Uncovered location | Reason |
| --- | --- | --- |
| `src/io/reader/reader.c` | Line 90, branch 6 | A successfully initialized reader cannot have a null buffer and positive size. The public contract requires callers to treat cursor fields as read-only. |
| `src/io/writer/writer.c` | Line 85, branch 4 | Writer initialization rejects a null buffer with positive capacity. Reaching this outcome would require violating the initialized cursor contract. |

The native-size checks in `src/core/size.c` and
`src/core/internal/validation.h` compile only when `SIZE_MAX < TLV_SIZE_MAX`.
On 32-bit targets the Core cases check rejection of the first unrepresentable
count, its precedence over wire length errors, and preservation of the caller's
output.

## Public API behavior

Each row names one representative CTest case. The gate compares the table
with the public Core, IO and [Document](document.md) header declarations,
checks that each function executed, and requires the named case to pass in
the same coverage run, including the [wire import](document-import.md)
and [encoding](document-encode.md) functions. Function execution counts cover the entire suite.
Reviewers verify that the named test exercises the mapped function and
asserts its expected behavior.

| Public function | Behavioral test |
| --- | --- |
| `tlv_size_to_native` | `CoreSize.ConvertsRepresentableCountsToNative` |
| `tlv_size_add` | `CoreSize.ReportsOverflowAndPreservesOutput` |
| `tlv_value_init` | `CoreValue.AShallowCopyKeepsBorrowingTheOriginalBytes` |
| `tlv_value_validate` | `CoreValue.RejectsMissingDataAndPreservesTheDestination` |
| `tlv_result_category` | `CoreResult.ClassifiesAndDescribesEveryNamedResult` |
| `tlv_result_string` | `CoreResult.ClassifiesAndDescribesEveryNamedResult` |
| `tlv_fixed_length_read` | `WireLayouts/FixedLength.ReadsExactlyOneField/BigEndian1` |
| `tlv_fixed_length_write` | `WireLayouts/FixedLength.MeasuresAndWritesExactlyOneField/LittleEndian3` |
| `tlv_fixed_header_size` | `FixedMeasurement.MeasuresAnExactNativeHeaderAndRejectsTheNextWidth` |
| `tlv_fixed_element_size` | `FixedElementSize.RejectsMismatchedTagWidths` |
| `tlv_classify` | `CoreStructure.RejectsEndAndUnreportedOrUnknownKinds` |
| `tlv_read` | `WireLayouts/ReaderLayout.BorrowsOnlyTheFirstElement/BigEndian1` |
| `tlv_read_with_diagnostic` | `ReadDiagnostic.LocatesEachIncompleteFieldFromTheStartOfTheSuppliedBuffer` |
| `tlv_reader_init` | `ReaderArguments.InvalidInitializationPreservesTheCurrentStream` |
| `tlv_reader_next` | `ReaderStream.CopiesTheFormatAndAdvancesIndependentCursors` |
| `tlv_reader_next_with_diagnostic` | `ReadDiagnostic.LocatesEachIncompleteFieldFromTheStartOfTheSuppliedBuffer` |
| `tlv_tree_reader_init` | `TreeReaderArguments.InitializationRejectsMissingArgumentsAndPreservesTheCursor` |
| `tlv_tree_reader_next` | `TreeReaderFailures.ReportsAChildBeyondItsParentAsNesting` |
| `tlv_tree_reader_next_with_diagnostic` | `TreeReaderTraversal.PublishesTheDocumentedEvents` |
| `tlv_tree_reader_skip` | `TreeReaderSkip.ClosesTheInnermostElementWithoutReadingItsChildren` |
| `tlv_tree_writer_init` | `TreeWriterArguments.InitializationPreservesStateOnFailure` |
| `tlv_tree_writer_write` | `TreeWriterEncoding.EncodesNestedAndEmptyElementsAtExactCapacity` |
| `tlv_tree_writer_write_with_diagnostic` | `TreeWriterCapacity.ReportsTheFirstEventThatDoesNotFit` |
| `tlv_tree_writer_finish` | `TreeWriterEncoding.FinalizationChecksBalanceAndAllowsAnotherRoot` |
| `tlv_write` | `IOWrite.EncodesTheTagLengthAndPayloadForEveryLayout` |
| `tlv_write_with_diagnostic` | `WriteDiagnostic.ReportsTheWholeElementAndTheCapacityOfTheSuppliedSlice` |
| `tlv_writer_init` | `IOWriter.RetriesAfterShortAppendAndKeepsItsFormatSnapshot` |
| `tlv_writer_write` | `IOWriter.RetriesAfterShortAppendAndKeepsItsFormatSnapshot` |
| `tlv_writer_write_with_diagnostic` | `WriteDiagnostic.ReportsCommittedOffsetAndRemainingSpaceForAShortAppend` |
| `tlv_document_create` | `DocumentCreate.UsesACopyOfTheCallersAllocatorAndContext` |
| `tlv_document_destroy` | `DocumentDestroy.ReleasesEveryNodeOfDeepAndWideTreesExactlyOnce` |
| `tlv_document_revision` | `DocumentRevision.StartsAtZeroAndRejectsNullArguments` |
| `tlv_document_first_child` | `DocumentNavigation.WalksRootsAndChildrenInInsertionOrderBothWays` |
| `tlv_document_last_child` | `DocumentNavigation.WalksRootsAndChildrenInInsertionOrderBothWays` |
| `tlv_document_next_sibling` | `DocumentNavigation.WalksRootsAndChildrenInInsertionOrderBothWays` |
| `tlv_document_prev_sibling` | `DocumentNavigation.WalksRootsAndChildrenInInsertionOrderBothWays` |
| `tlv_document_parent` | `DocumentNavigation.ClimbsAndWalksTreesAThousandNodesDeepAndWide` |
| `tlv_document_kind` | `DocumentNavigation.PrimitiveAndEmptyConstructedNodesHaveNoChildren` |
| `tlv_document_element` | `DocumentElement.ViewsTheOwnedTagAndPayload` |
| `tlv_document_find_child` | `DocumentLookup.FindsEachDirectChildWithTheTagInOrder` |
| `tlv_document_insert` | `DocumentInsert.AppendsAndInsertsBeforeRootsAndChildrenInTheRequestedOrder` |
| `tlv_document_erase` | `DocumentErase.RemovesANodeWithItsDescendantsAndReleasesTheirBlocks` |
| `tlv_document_replace` | `DocumentReplace.PutsTheNewNodeInTheOldPositionAndCanChangeItsKind` |
| `tlv_document_parse` | `DocumentParse.ParsesTheDocumentedExampleInWireOrder` |
| `tlv_document_insert_constructed` | `DocumentWireEdit.InsertsNestedAndEmptyConstructedValuesInOrder` |
| `tlv_document_replace_constructed` | `DocumentWireEdit.ReplacesInPlaceAndCopiesBytesBorrowedFromTheRemovedSubtree` |
| `tlv_document_insert_subtree` | `DocumentImport.MaterializesOnlyTheSelectedTreeReaderElement` |
| `tlv_document_builder_create` | `DocumentBuilderCreate.ValidatesLikeDocumentCreateAndLeavesNothingOnFailure` |
| `tlv_document_builder_destroy` | `DocumentBuilder.DestroyReleasesTheUnfinishedDocumentWithoutClassifying` |
| `tlv_document_builder_add` | `DocumentBuilder.BuildsTheDocumentedTreeAndIgnoresTheReaderOutputs` |
| `tlv_document_builder_finish` | `DocumentBuilder.FinishesOnlyWhenNoNodeIsOpenAndOnlyOnce` |
| `tlv_document_source_location` | `DocumentSourceLocation.EditsKeepRecordedLocationsAndImportEachSubtreeFromItsOwnInput` |
| `tlv_document_measure` | `DocumentEncode.WritesEachLengthInTheDestinationWidthAndByteOrder` |
| `tlv_document_encode` | `DocumentEncode.EncodesTheDocumentedExampleAndEachSubtree` |

The coverage build runs the inline C++17 interfaces against the same inputs
as their C counterparts. The CTest runner requires the equivalence cases to
pass before the coverage driver reports line and branch counts for the C
implementation. Compile-time assertions also check view type distinctions,
result code conversions and the `noexcept` contract.

| C++ Core operations | Behavioral test |
| --- | --- |
| `result_category`, `result_string` and result conversions | `CoreResult.ClassifiesAndDescribesEveryNamedResult`, `CoreResult.ReturnsTheFallbackForUnassignedCodes` |
| `to_c`, `from_c` for diagnostics | `CppCore.RoundTripsDiagnosticFieldsAndFullWidthCounts` |
| `to_c`, `from_c` for borrowed views | `CppCore.CopiedDescriptorsKeepBorrowingTheOriginalStorage` |
| `make_value_view`, `validate` | `CppCore.ValidatesBorrowedValuesAndPreservesTheDestinationOnFailure` |
| `size_add`, `size_to_native` | `CppCore.ChecksLogicalAndNativeSizeLimits` |
| `to_c`, `from_c` for format settings and byte order, and `header_size` | `CppFixed.ConvertsConfigurationByValueAndValidatesHeaderSize` |
| `from_c` and `to_c` for unknown and unnamed byte orders | `CppFixed.ConvertsUnknownByteOrdersBetweenCAndCpp` |
| `element_size` | `CppFixed.MeasuresElementsAndPreservesSizeOnError` |
| `read_length`, `write_length` | `CppFixed.ReadsAndWritesExactlyTheSelectedFieldInBothOrders`, `CppFixed.PreservesFieldOutputsAndReportsTruncation` |

| C++ IO operations | Behavioral test |
| --- | --- |
| `write` results, diagnostics and output state on failure | `CppWriter.OneShotFailuresMatchCResultsAndDiagnostics` |
| `writer::init`, `writer::format`, `writer::write` and `writer::position` across invalid appends and reinitialization | `CppWriter.AppendsEmptyAndNonEmptyValuesAcrossAnInvalidElement`, `CppWriter.ReinitializationSwitchesBufferAndFormatOnlyOnSuccess` |
| `read` with and without diagnostics | `CppReader.OneShotMatchesCAtEveryPrefix` |
| `reader::init`, `reader::format` and reinitialization | `CppReader.PreservesTheCursorOnInvalidInitialization`, `CppReader.CopiesCursorsAndBorrowsTheInput` |
| `reader::next`, `reader::position` and cursor copies | `CppReader.CopiesCursorsAndBorrowsTheInput`, `CppReader.ReportsStreamOffsetsAndPreservesStateOnFailure` |
