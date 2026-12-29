# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Marek Cingel

cmake_minimum_required(VERSION 3.21)
project(DocumentComparison LANGUAGES C CXX)

# Compile the production libraries from the named checkout, then link the same
# measurement sources against each revision.
add_subdirectory("${OPENTLV_SOURCE}" library)
set(OpenTLV_SOURCE_DIR "${OPENTLV_SOURCE}")
set(OPENTLV_BUILD_BENCHMARKS ON)
set(OPENTLV_BUILD_CALLGRIND ON)
# The Document and structural IO comparison also runs against revisions without BER.
set(opentlv_document_comparison ON)
add_subdirectory(.. benchmarks)
