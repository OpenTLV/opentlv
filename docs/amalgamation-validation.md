# Standalone consumer qualification and footprint

The full BER Document workload on x86-64 Linux used 45157 linked text bytes with the amalgamation and 42346 with the modular static libraries at `-Os`. Enabling section garbage collection brought those figures to 22874 and 23188 bytes. The table below separates the effect of section collection from link-time optimization (LTO). These are hosted ELF measurements. An embedded target's startup code, linker script, compiler and application determine its flash and RAM use.

## Consumer and behavior checks

The [qualification driver](../tests/composition/qualify.py) generates seven static selections. For each, the [standalone build commands](../tests/composition/standalone.sh) compile one C99 implementation object and link it into both a C executable and a two-translation-unit C++17 executable. The C and C++ clients run in a temporary directory with only their fixtures and the three published files. The shell's tool search path contains the C and C++ compiler drivers, assembler and linker. Compiler dependency files identify every OpenTLV header used by each translation unit.

| Selection | C symbols | C99 workload |
| --- | ---: | --- |
| Core | 22 | Decode Fixed TLV, diagnose a truncated value and encode the original bytes |
| BER | 31 | Decode a padded definite length, diagnose a truncated value and emit the shortest length |
| IO | 40 | Write and read Fixed tree events with two primitive children |
| Format IO | 42 | Round-trip Fixed flat and structural cursors |
| BER + Format IO | 51 | Read BER elements and normalize their encodings |
| Document | 99 | Parse three Fixed roots, erase the second occurrence and encode the retained roots |
| Full | 108 | Parse an indefinite BER container, replace its child's payload, set the parent to definite form and encode |

Each workload also links against the modular archives for the same selection. The checks compare exit status and output, including the result, field, offset and byte counts of a truncated value. Both framing workloads produce `04 01 AB`. The [Document edit](../tests/composition/document_edit.c) yields `30 04 04 02 BB CC`, and the short-output attempt reports six bytes required. The C++ BER example traverses and re-emits nested definite and indefinite containers in both builds.

GNU ld wraps calls from the linked C objects to `malloc`, `calloc`, `realloc` and `free` in a separate run. Core, BER and both cursor workloads made zero calls. Each Document workload made four allocation requests and four releases in each build. In the full workload the counter stayed constant through read-only measurement, short-output preflight and successful encoding. The counts cover calls from the linked test and library objects. The footprint runs omit the wrappers.

The C object must match the reviewed symbol inventory for its resolved modules, including Document's private link dependencies. Compiling the complete implementation together checks for private-name collisions. The C++ peers share the one C object and check the Format IO function address across languages when selected. A negative link test forces both the amalgamation and modular Core into the same executable and requires a duplicate OpenTLV definition. The separate [manifest test](../tests/composition/check_manifest.py) checks public header membership and compares all three generated files and the manifest byte for byte across clean LF and CRLF trees with reordered and repeated selections.

## Reproduce

Run from the repository root on Linux with GCC, G++, GNU Binutils, CMake, Ninja and Python 3.8 or later. Python and CMake drive generation, the modular comparison and reporting. The staged consumer build uses the shell and native toolchain.

```sh
CC=gcc-13 CXX=g++-13 python3 -B tests/composition/qualify.py --output build/amalgamation.json
CC=gcc-13 CXX=g++-13 python3 -B tests/composition/check_manifest.py "$(command -v cmake)" /tmp -G Ninja
```

The static `resource-usage` CI leg publishes `amalgamation.json` in its existing report artifact. The JSON includes the toolchain, revision, symbol counts, observed results, flags and file sizes in bytes. The following sample used library revision `5f9e60304dd4`, GCC/G++ 13.4.0, GNU ld 2.46 and the `x86_64-linux-gnu` target. Two clean runs from the same checkout produced byte-identical JSON reports.

## Source and linked footprint

Modular source totals count each resolved manifest input once, by extension, with CRLF normalized to LF. Generated totals count the bytes in the three distributed files. Core and BER use the [same framing client](../tests/composition/frame.c) with the matching initializer. Full uses the Document edit above. Within each row of the comparison the application code, compiler, optimization and link flags match.

| Selection | Distribution | C source bytes | C header bytes | C++ header bytes |
| --- | --- | ---: | ---: | ---: |
| core | Modular | 43229 | 45251 | 34942 |
| core | Amalgamation | 49545 | 40753 | 35187 |
| ber | Modular | 59368 | 53122 | 39536 |
| ber | Amalgamation | 70214 | 44065 | 39754 |
| full | Modular | 150965 | 159345 | 78959 |
| full | Amalgamation | 205440 | 105107 | 78314 |

All profiles use `-Os -DNDEBUG`. The GC profile adds `-ffunction-sections -fdata-sections` at compilation and `-Wl,--gc-sections` at link time. LTO adds `-flto` at both stages. The combined profile enables both options. For LTO, GCC gets a stable random seed per translation unit. The driver preprocesses the amalgamated source in the consumer directory and compiles that input from `/` so the temporary directory name does not affect the compressed LTO object size.

Object bytes are the sum of the unstripped modular library objects or the size of the single amalgamated object, before linking the application. LTO objects include compiler intermediate data. GNU `size --format=berkeley` reports linked text (including read-only data), initialized data and BSS for the executable. BSS was eight bytes in every row. The executables use the system C runtime and include the workload's checks and output.

| Profile | Selection | Modular objects | Amalg. object | Modular text | Amalg. text | Modular data | Amalg. data |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| base | core | 23544 | 16328 | 11822 | 12760 | 656 | 656 |
| base | ber | 31392 | 22800 | 16430 | 17364 | 784 | 784 |
| base | full | 88192 | 61136 | 42346 | 45157 | 808 | 808 |
| gc | core | 29096 | 22872 | 9990 | 10008 | 648 | 648 |
| gc | ber | 40728 | 33368 | 12345 | 12387 | 776 | 776 |
| gc | full | 121648 | 97704 | 23188 | 22874 | 800 | 800 |
| lto | core | 125008 | 89904 | 7653 | 7653 | 656 | 656 |
| lto | ber | 177432 | 132272 | 9993 | 9993 | 784 | 784 |
| lto | full | 548768 | 366376 | 16419 | 16406 | 808 | 808 |
| gc+lto | core | 125288 | 89944 | 7649 | 7649 | 648 | 648 |
| gc+lto | ber | 177752 | 132312 | 9989 | 9989 | 776 | 776 |
| gc+lto | full | 549528 | 366416 | 16415 | 16402 | 800 | 800 |
