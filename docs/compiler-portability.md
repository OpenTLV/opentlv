# Compiler portability policy

The public headers target C99 and the C++ wrappers require C++17. A newer
language mode may improve diagnostics without raising either minimum. MSVC
builds exercise the C dialect selected by CMake and the installed toolset.
MSVC provides C11 and C17 switches and has no strict C99 mode.
[Microsoft C language modes](https://learn.microsoft.com/en-us/cpp/build/reference/std-specify-language-standard-version#c-standards-support)

## Headers and names

Keep language and capability detection in
[`opentlv/core/compiler.h`](../include/opentlv/core/compiler.h).
Compare `OPENTLV_C_VERSION` with `OPENTLV_C99`, `OPENTLV_C11`, `OPENTLV_C17`
or `OPENTLV_C23`, or use `OPENTLV_HAS_C11`, `OPENTLV_HAS_C17` and
`OPENTLV_HAS_C23` in preprocessor conditions. The version defaults to the
C99 value in C++ and when C supplies no version macro. Use `__cplusplus` or
`_MSVC_LANG` to select C++ features. Prefer a standard spelling in a language
mode that supports it. For extensions, query `OPENTLV_HAS_ATTRIBUTE(name)`,
`OPENTLV_HAS_BUILTIN(name)` or `OPENTLV_HAS_DECLSPEC_ATTRIBUTE(name)`.
Each yields zero when its compiler probe is unavailable.

Public macros use `OPENTLV_`. Private portability helpers use
`OPENTLV_DETAIL_`. Undefine a header-local helper after its last expansion
when possible. Put shared implementation-only helpers under
`src/<module>/internal/`, outside the installation. Use a unique path-derived
include guard and reject user predefinitions of public attributes and the
planned assertion before defining them. Keep native `static inline` for
header-defined functions. Keep language detection in `compiler.h` to avoid
duplicating it in a separate `language.h`.
The [naming conventions](../NAMING.md#macros) cover export annotations,
reserved identifiers and header guards.

## Public inventory

The first three macros are available from
[`opentlv/core/attributes.h`](../include/opentlv/core/attributes.h).
A diagnostic macro may expand to nothing because a caller can still perform
the operation correctly. A semantic macro must enforce its documented
guarantee in every supported mode or reject the unsupported use at compile time.

| Candidate | Decision | Syntax, purpose and fallback |
| --- | --- | --- |
| `OPENTLV_NODISCARD` | Retain | Prefix a function declaration, e.g. `OPENTLV_NODISCARD int read_value(void);`, when callers must inspect its result. Use `[[nodiscard]]` in C++17 or C23, then detected `warn_unused_result`, then an empty expansion. |
| `OPENTLV_MAYBE_UNUSED` | Retain | Prefix an intentionally unused declaration, e.g. `OPENTLV_MAYBE_UNUSED int value;`. Use `[[maybe_unused]]` in C++17 or C23, then detected `unused`, then an empty expansion. |
| `OPENTLV_FALLTHROUGH` | Retain | Write `OPENTLV_FALLTHROUGH;` immediately before the next case label after intentional fallthrough. Use `[[fallthrough]]` in C++17 or C23, then detected `fallthrough`. With an empty expansion the caller's semicolon forms a null statement. |
| `OPENTLV_STATIC_ASSERT(expr, msg)` | Approve for #167 | A C99 consumer can check the ABI of caller-owned storage in a header shared with C++. For example, on the supported x86/x64 profiles, `OPENTLV_STATIC_ASSERT(offsetof(opentlv_frame_t, end) == sizeof(size_t), "frame layout");` checks the workspace member offset. |
| `OPENTLV_DEPRECATED` | Defer | Introduce a diagnostic and its message syntax when a supported public declaration has a replacement and a deprecation period. |
| `OPENTLV_NORETURN` | Defer | The public error paths return result codes. A future declaration needs a proven non-returning contract before callers or compilers may rely on it. |
| `OPENTLV_ALIGNAS` | Defer | Current caller-owned records use their native alignment. An explicit requirement would affect allocation and ABI and needs a concrete record and matching allocator contract. |
| `OPENTLV_ALIGNOF` | Defer | Consumers supply typed workspace arrays and the Document allocator promises malloc-compatible storage. The existing C++ ABI probe can query alignment directly. Revisit for a C API that needs a type alignment value. |

For #167, the assertion takes an integer constant expression and a string
literal, with a caller-supplied semicolon at file or block scope. Use
`static_assert` in C++17 and C23 and `_Static_assert` in C11/C17.
The C99 fallback must diagnose a false or nonconstant expression at compile
time, introduce no storage, and compile cleanly across repeated declarations
and headers with assertions on the same line number. Its diagnostic may omit
the message text. Keep the existing public include paths. Native C++ template
checks can continue to use `static_assert`.

## Private inventory

A shared private macro needs a reusable purpose in the implementation.
For semantic annotations, prove the contract at every caller. For production
optimization, record a representative workload and a measured benefit before
applying the hint.

| Candidate | Decision | Rationale |
| --- | --- | --- |
| `OPENTLV_DETAIL_NONNULL` | Defer | Optional diagnostics and empty views permit null pointers. A candidate helper needs a per-parameter proof that also preserves any required null-input checks. |
| `OPENTLV_DETAIL_RESTRICT` | Defer | Some public operations require separate output storage. Extending an aliasing promise to private accesses requires a caller and lifetime audit plus a measured benefit. |
| `OPENTLV_DETAIL_FORCE_INLINE` | Defer | Fixed-field helpers already use native `static inline`. A forced form needs evidence that call overhead warrants its code-size cost and must preserve linkage. |
| `OPENTLV_DETAIL_LIKELY` | Defer | A success path alone does not establish branch frequency. Revisit with a representative branch profile and a measured improvement. |
| `OPENTLV_DETAIL_UNLIKELY` | Defer | Malformed input and short buffers are ordinary parser outcomes. A cold-path hint needs measurements for the relevant input distribution. |

## Hosted compiler evidence

The following results come from [Fixed TLV run 48799915598](https://github.com/OpenTLV/opentlv/actions/runs/48799915598).
The [workflow](../.github/workflows/fixed-tlv.yml) runs additional steps on
scheduled and manually dispatched builds.

| Compiler | Executed checks | Coverage limits in this run |
| --- | --- | --- |
| GCC 13.3, Linux x64 | Debug and Release contracts. The standalone header and attribute probes passed in C99, C11, C17 and C++17, including rejection of the C++ umbrella in C++11/14. | The probe skipped final C23 because the compiler reported a draft mode. [Linux job log](https://github.com/OpenTLV/opentlv/actions/runs/48799915598/job/150035149252) |
| Clang 18.1.3, Linux x64 | Release contracts and Debug contracts with AddressSanitizer and UndefinedBehaviorSanitizer passed. | The separate Clang public-header and attribute probe step was skipped. |
| clang-cl, Windows | None in this run. | The header script accepts `--clang-cl clang-cl` and checks the Windows MSVC target. Hosted execution of that command is unverified. |
| MSVC v143, Windows | Contracts, ABI layout and native-size cases passed on [x86 Release](https://github.com/OpenTLV/opentlv/actions/runs/48799915598/job/150035149491) and [x64 Debug](https://github.com/OpenTLV/opentlv/actions/runs/48799915598/job/150035149273). | Windows package checks and repeated contracts were skipped. These builds did not exercise the standalone attribute diagnostic probes. |

MSVC C can compile the three diagnostic annotations with empty expansions.
A separate local x64 probe discarded the result of an `OPENTLV_NODISCARD`
function. With `/W4 /WX`, MSVC accepted the call in both `/std:c11` and
`/std:c17` and diagnosed it with C4834 in `/std:c++17`.
With GCC's `warn_unused_result`, even a cast to `void` can still warn.

## Implementation and coverage

The source inventory below uses revision `bb5ab93`.
Track definitions, documentation and verification probes against the approved
macro inventory. Count usage against applicable production sites for each
macro. Record compiler/mode skips alongside probe results.
Use N/A for usage only after identifying why there is no relevant site.
An outstanding implementation or caller audit is pending.

- **Public definitions and probes ([#167](https://github.com/OpenTLV/opentlv/issues/167)).**
  Of four approved public candidates, three are defined, four are documented
  here, and three have [verification probes](../tests/check_public_api.py).
  Implement the assertion, test true, false and nonconstant expressions, predefinition,
  and repeated use in strict C99 and supported C/C++ modes. Exercise a C
  consumer against the [layout baseline](../tests/baselines/v0.2.0/abi_layout.cpp)
  and retain its size, alignment and member-offset checks.
- **Applicable result checks ([#166](https://github.com/OpenTLV/opentlv/issues/166)).**
  The baseline has 52 annotated C exports and 74 annotated C++ declarations
  or definitions including helpers. Review callers of all 47 private C
  value-returning functions (7 Core, 10 IO, 30 Document). Of these, 27 return
  status and 20 return other values. None are annotated at the baseline.
  Record additions, removals and legitimate discards, then report annotated
  sites over applicable sites. The target is every applicable site.
- **Other production uses.** At the audit baseline, the two production
  switches return from every case, so fallthrough usage is N/A.
  `OPENTLV_MAYBE_UNUSED` has zero production uses. The Document callbacks
  explicitly discard unused parameters, which also handles compilers with
  empty attribute expansions. The assertion's C consumer check is pending #167.
- **Private definitions ([#168](https://github.com/OpenTLV/opentlv/issues/168)).**
  All five candidates are deferred. The approved private inventory is empty,
  so this decision requires zero definitions, probes or production uses.
  Reopen a candidate when its evidence meets the criteria above.
