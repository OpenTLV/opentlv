# Production coverage gates

CI measures Core, IO and Document on Ubuntu 24.04 x86-64 with GCC, G++,
and gcov 13.3.0. It builds the production libraries at `-O0` with atomic
coverage counters because the Document tests exercise concurrent readers.
The Core, IO, Document and integration GoogleTest suites link those libraries. CTest runs the cases sequentially against one set of counters. The
gate requires every production `.c` file under
`src/`, including newly added files, plus `src/core/internal/fixed.h`,
`src/core/internal/fixed_reader.h`, `src/core/internal/fixed_writer.h`, `src/core/internal/validation.h`,
`src/core/internal/diagnostic.h`, `src/core/internal/variable.h`, the installed Core and IO detail framing headers and
`src/document/internal/storage.h`.
A missing source or an additional instrumented header under `src/` fails the
scope check. The generic IO contract suite exercises both the compiled cursor
implementation used by Document and the header-defined C operations. The latter run
with C++ exception handling disabled to match C99 control flow. Test code and
GoogleTest are outside the measured sources.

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
| `src/io/reader/reader.c` | Line 50, branch 6 | A successfully initialized reader cannot have a null buffer and positive size. The public contract requires callers to treat cursor fields as read-only. |
| `src/io/writer/writer.c` | Line 79, branch 4 | Writer initialization rejects a null buffer with positive capacity. Reaching this outcome would require violating the initialized cursor contract. |

The native-size checks in `src/core/size.c` and
`src/core/internal/validation.h` compile only when `SIZE_MAX < OPENTLV_SIZE_MAX`.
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
| `opentlv_size_to_native` | `CoreSize.ConvertsRepresentableCountsToNative` |
| `opentlv_size_add` | `CoreSize.ReportsOverflowAndPreservesOutput` |
| `opentlv_value_init` | `CoreValue.AShallowCopyKeepsBorrowingTheOriginalBytes` |
| `opentlv_value_validate` | `CoreValue.RejectsMissingDataAndPreservesTheDestination` |
| `opentlv_result_category` | `CoreResult.ClassifiesAndDescribesEveryNamedResult` |
| `opentlv_result_string` | `CoreResult.ClassifiesAndDescribesEveryNamedResult` |
| `opentlv_fixed_length_read` | `WireLayouts/FixedLength.ReadsExactlyOneField/BigEndian1` |
| `opentlv_fixed_length_write` | `WireLayouts/FixedLength.MeasuresAndWritesExactlyOneField/LittleEndian3` |
| `opentlv_format_init` | `GenericFormat.ValidatesCapabilitiesAndPreservesPreviousDescriptor` |
| `opentlv_format_init_fixed` | `GenericFormat.FixedDescriptorOwnsWidthsAndMatchesEveryLengthEncoding` |
| `opentlv_format_init_ber` | `Ber.IdentifierAndLengthBoundaries` |
| `opentlv_ber_default_limits` | `BerFields.NumericIdentifiers` |
| `opentlv_ber_identifier_read` | `BerFields.RawWidthSyntaxAndNumericOverflow` |
| `opentlv_ber_identifier_number` | `BerFields.RawWidthSyntaxAndNumericOverflow` |
| `opentlv_ber_identifier_measure` | `BerFields.NumericIdentifiers` |
| `opentlv_ber_identifier_encode` | `BerFields.NumericIdentifiers` |
| `opentlv_ber_length_read` | `BerFields.PaddedAndInvalidLengths` |
| `opentlv_ber_length_measure` | `BerFields.DefiniteLengthBoundaries` |
| `opentlv_ber_length_encode` | `BerFields.DefiniteLengthBoundaries` |
| `opentlv_format_decode_with_workspace` | `BerStream.FlatResumesAtEveryByteAndPublishesExactRanges` |
| `opentlv_format_scan_event` | `BerStream.PhysicalShortageAndEnclosingBoundsHaveDistinctDiagnostics` |
| `opentlv_format_reader_init_workspace` | `BerStream.FlatResumesAtEveryByteAndPublishesExactRanges` |
| `opentlv_format_reader_extend` | `BerStream.FlatResumesAtEveryByteAndPublishesExactRanges` |
| `opentlv_format_tree_reader_init_workspace` | `BerStream.SkipValidatesMixedDescendantsBeforeCommitting` |
| `opentlv_format_tree_reader_extend` | `BerStream.SkipValidatesMixedDescendantsBeforeCommitting` |
| `opentlv_format_tree_reader_skip_diagnostic` | `BerStream.SkipValidatesMixedDescendantsBeforeCommitting` |
| `opentlv_format_measure_form` | `BerWrite.CheckedSizesDistinguishFormDepthAndOverflow` |
| `opentlv_format_measure_checked` | `BerWrite.MalformedDescendantsTakePrecedenceOverCapacity` |
| `opentlv_format_encode_form` | `BerWrite.FlatPreflightPreservesChildrenAndAppendsOneTrailer` |
| `opentlv_format_writer_init_workspace` | `BerWrite.FlatPreflightPreservesChildrenAndAppendsOneTrailer` |
| `opentlv_format_writer_write_form` | `BerWrite.FlatPreflightPreservesChildrenAndAppendsOneTrailer` |
| `opentlv_format_writer_extend` | `BerWrite.FlatPreflightPreservesChildrenAndAppendsOneTrailer` |
| `opentlv_format_tree_writer_write_form` | `BerWrite.TreeReservesTrailersAndRetriesWithoutRewriting` |
| `opentlv_format_tree_writer_extend` | `BerWrite.TreeReservesTrailersAndRetriesWithoutRewriting` |
| `opentlv_format_decode` | `GenericFormat.BoundsTagLengthValueAndTrailerBeforePublication` |
| `opentlv_format_classify` | `GenericFormat.BoundsTagLengthValueAndTrailerBeforePublication` |
| `opentlv_format_measure` | `GenericFormat.FixedLogicalAndNativeLimitsPreserveOutputs` |
| `opentlv_format_encode` | `GenericFormat.PreflightsSizesAndChecksBothEmissionCounts` |
| `opentlv_fixed_format_header_size` | `FixedMeasurement.MeasuresAnExactNativeHeaderAndRejectsTheNextWidth` |
| `opentlv_fixed_format_element_size` | `FixedElementSize.RejectsMismatchedTagWidths` |
| `opentlv_classifier_classify` | `CoreStructure.RejectsEndAndUnreportedOrUnknownKinds` |
| `opentlv_format_reader_init` | `FormatIO.FlatCursorsCopyDescriptorsAndRebaseDiagnosticsOnce` |
| `opentlv_format_reader_next` | `FormatIO.FlatCursorsCopyDescriptorsAndRebaseDiagnosticsOnce` |
| `opentlv_format_writer_init` | `FormatIO.FlatCursorsCopyDescriptorsAndRebaseDiagnosticsOnce` |
| `opentlv_format_writer_write` | `FormatIO.FlatCursorsCopyDescriptorsAndRebaseDiagnosticsOnce` |
| `opentlv_format_tree_reader_init` | `FormatIO.MeasuresNormalizedChildrenAndResumesPastBothTrailers` |
| `opentlv_format_tree_reader_next` | `FormatIO.MeasuresNormalizedChildrenAndResumesPastBothTrailers` |
| `opentlv_format_tree_reader_skip` | `FormatIO.TreeReaderBoundsChildrenSkipsAndValidatesCompleteParent` |
| `opentlv_format_tree_writer_init` | `FormatIO.WriterPreflightsExtentsAndCanRetryFailedEvents` |
| `opentlv_format_tree_writer_write` | `FormatIO.WriterPreflightsExtentsAndCanRetryFailedEvents` |
| `opentlv_format_tree_writer_finish` | `FormatIO.FixedMeasuredAndUnmeasuredReservationsCanNestInEitherOrder` |
| `opentlv_element_read` | `WireLayouts/ReaderLayout.BorrowsOnlyTheFirstElement/BigEndian1` |
| `opentlv_element_read_with_diagnostic` | `ReadDiagnostic.LocatesEachIncompleteFieldFromTheStartOfTheSuppliedBuffer` |
| `opentlv_reader_init` | `ReaderArguments.InvalidInitializationPreservesTheCurrentStream` |
| `opentlv_reader_next` | `ReaderStream.CopiesTheFormatAndAdvancesIndependentCursors` |
| `opentlv_reader_next_with_diagnostic` | `ReadDiagnostic.LocatesEachIncompleteFieldFromTheStartOfTheSuppliedBuffer` |
| `opentlv_tree_reader_init` | `TreeReaderArguments.InitializationRejectsMissingArgumentsAndPreservesTheCursor` |
| `opentlv_tree_reader_next` | `TreeReaderFailures.ReportsAChildBeyondItsParentAsNesting` |
| `opentlv_tree_reader_next_with_diagnostic` | `TreeReaderTraversal.PublishesTheDocumentedEvents` |
| `opentlv_tree_reader_skip` | `TreeReaderSkip.ClosesTheInnermostElementWithoutReadingItsChildren` |
| `opentlv_tree_writer_init` | `TreeWriterArguments.InitializationPreservesStateOnFailure` |
| `opentlv_tree_writer_write` | `TreeWriterEncoding.EncodesNestedAndEmptyElementsAtExactCapacity` |
| `opentlv_tree_writer_write_with_diagnostic` | `TreeWriterCapacity.ReportsTheFirstEventThatDoesNotFit` |
| `opentlv_tree_writer_finish` | `TreeWriterEncoding.FinalizationChecksBalanceAndAllowsAnotherRoot` |
| `opentlv_element_write` | `IOWrite.EncodesTheTagLengthAndPayloadForEveryLayout` |
| `opentlv_element_write_with_diagnostic` | `WriteDiagnostic.ReportsTheWholeElementAndTheCapacityOfTheSuppliedSlice` |
| `opentlv_writer_init` | `IOWriter.RetriesAfterShortAppendAndKeepsItsFormatSnapshot` |
| `opentlv_writer_write` | `IOWriter.RetriesAfterShortAppendAndKeepsItsFormatSnapshot` |
| `opentlv_writer_write_with_diagnostic` | `WriteDiagnostic.ReportsCommittedOffsetAndRemainingSpaceForAShortAppend` |
| `opentlv_document_create` | `DocumentCreate.UsesACopyOfTheCallersAllocatorAndContext` |
| `opentlv_document_destroy` | `DocumentDestroy.ReleasesEveryNodeOfDeepAndWideTreesExactlyOnce` |
| `opentlv_document_revision` | `DocumentRevision.StartsAtZeroAndRejectsNullArguments` |
| `opentlv_document_first_child` | `DocumentNavigation.WalksRootsAndChildrenInInsertionOrderBothWays` |
| `opentlv_document_last_child` | `DocumentNavigation.WalksRootsAndChildrenInInsertionOrderBothWays` |
| `opentlv_document_next_sibling` | `DocumentNavigation.WalksRootsAndChildrenInInsertionOrderBothWays` |
| `opentlv_document_prev_sibling` | `DocumentNavigation.WalksRootsAndChildrenInInsertionOrderBothWays` |
| `opentlv_document_parent` | `DocumentNavigation.ClimbsAndWalksTreesAThousandNodesDeepAndWide` |
| `opentlv_document_kind` | `DocumentNavigation.PrimitiveAndEmptyConstructedNodesHaveNoChildren` |
| `opentlv_document_element` | `DocumentElement.ViewsTheOwnedTagAndPayload` |
| `opentlv_document_find_child` | `DocumentLookup.FindsEachDirectChildWithTheTagInOrder` |
| `opentlv_document_insert` | `DocumentInsert.AppendsAndInsertsBeforeRootsAndChildrenInTheRequestedOrder` |
| `opentlv_document_erase` | `DocumentErase.RemovesANodeWithItsDescendantsAndReleasesTheirBlocks` |
| `opentlv_document_replace` | `DocumentReplace.PutsTheNewNodeInTheOldPositionAndCanChangeItsKind` |
| `opentlv_document_parse` | `DocumentParse.ParsesTheDocumentedExampleInWireOrder` |
| `opentlv_document_insert_constructed` | `DocumentWireEdit.InsertsNestedAndEmptyConstructedValuesInOrder` |
| `opentlv_document_replace_constructed` | `DocumentWireEdit.ReplacesInPlaceAndCopiesBytesBorrowedFromTheRemovedSubtree` |
| `opentlv_document_insert_subtree` | `DocumentImport.MaterializesOnlyTheSelectedTreeReaderElement` |
| `opentlv_document_builder_create` | `DocumentBuilderCreate.ValidatesLikeDocumentCreateAndLeavesNothingOnFailure` |
| `opentlv_document_builder_destroy` | `DocumentBuilder.DestroyReleasesTheUnfinishedDocumentWithoutClassifying` |
| `opentlv_document_builder_add` | `DocumentBuilder.BuildsTheDocumentedTreeAndIgnoresTheReaderOutputs` |
| `opentlv_document_builder_finish` | `DocumentBuilder.FinishesOnlyWhenNoNodeIsOpenAndOnlyOnce` |
| `opentlv_document_source_location` | `DocumentSourceLocation.EditsKeepRecordedLocationsAndImportEachSubtreeFromItsOwnInput` |
| `opentlv_document_measure` | `DocumentEncode.WritesEachLengthInTheDestinationWidthAndByteOrder` |
| `opentlv_document_encode` | `DocumentEncode.EncodesTheDocumentedExampleAndEachSubtree` |
| `opentlv_document_create_format` | `DocumentFormat.ParseReleasesEveryPartialTreeAndPreservesAnExistingOutput` |
| `opentlv_document_parse_format` | `DocumentFormat.NormalizesImportedSizesAndPropagatesHeaderTransitions` |
| `opentlv_document_insert_subtree_format` | `DocumentFormat.StagesSubtreeImportsAcrossEveryAllocationFailure` |
| `opentlv_document_insert_constructed_format` | `DocumentFormat.StagesSubtreeImportsAcrossEveryAllocationFailure` |
| `opentlv_document_replace_constructed_format` | `DocumentFormat.StagesSubtreeImportsAcrossEveryAllocationFailure` |
| `opentlv_document_builder_create_format` | `DocumentFormat.BuilderChecksSourceAndKindBeforePublishingAnEvent` |
| `opentlv_document_builder_add_source` | `DocumentFormat.RetriesClosingAnIncompleteContainerAndRejectsAnUnrepresentableErase` |
| `opentlv_document_source_span` | `DocumentFormat.NormalizesImportedSizesAndPropagatesHeaderTransitions` |
| `opentlv_document_node_form` | `Ber.DocumentPreservesFormsAndHistoricalSpans` |
| `opentlv_document_set_form` | `Ber.DocumentPreservesFormsAndHistoricalSpans` |
| `opentlv_document_builder_add_form` | `Ber.DocumentBuilderFormAndCloseSpan` |
| `opentlv_document_requirements` | `DocumentFormat.PlansEachDestinationNodeOnceAndPreflightsTheEntireSelection` |
| `opentlv_document_measure_format` | `DocumentFormat.PlansEachDestinationNodeOnceAndPreflightsTheEntireSelection` |
| `opentlv_document_encode_format` | `DocumentFormat.PlansEachDestinationNodeOnceAndPreflightsTheEntireSelection` |

The coverage build runs the inline C++17 interfaces against the same inputs
as their C counterparts. The CTest runner requires the equivalence cases to
pass before the coverage driver reports line and branch counts for the C
implementation. Compile-time assertions also check view type distinctions,
result code conversions and the `noexcept` contract.

| C++ Core operations | Behavioral test |
| --- | --- |
| `category`, `result_string` and result conversions | `CoreResult.ClassifiesAndDescribesEveryNamedResult`, `CoreResult.ReturnsTheFallbackForUnassignedCodes` |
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
