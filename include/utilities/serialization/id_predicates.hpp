/*
Author: Nels Frazier
Copyright (C) 2025 Lynker
------------------------------------------------------------------------
Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
------------------------------------------------------------------------
Application-defined predicates over SerializationRecord ids.

The serialization library treats `SerializationRecord::id` as an
opaque string — the producer composes it according to whatever
identity convention the application uses, and the consumer parses
it the same way. When a Reader is opened with an `IdPredicate`,
the library invokes the closure on each candidate record's id
during the index walk to decide eligibility. The library never
parses, splits, or interprets the id itself; the closure is the
only place where id semantics get applied.

This header provides the calling-convention type alias and a
small kit of stock helpers + combinators for common id-composition
schemes. Applications may freely supply their own closures —
the library calls them as opaque truth.

Segments and views
------------------
A segment is a token: a run of the key holding none of the separators
the library is handed, bounded at each end by one of them or by an end
of the key.

The separators are a set, so naming one twice or naming them in a
different order changes nothing; what orders the segments is where
the separators fall in the key, never how they were listed.

The predicates look at a *view* of a key under the separators.
This lets a scheme carry a hierarchy in its keys, without these
functions having to interpret it. The separators decompose a key
into an ordered run of segments; no segment among them is special.
Over that run the predicates ask three questions: does a leading
run of segments equal this prefix (segment_prefix), is this segment
among them (contains_segment), and is the segment at position n
this value (at_position). The more separators matched, the finer
the decomposition. What that means to callers is up to them.

Closure contract
----------------
- *Pure-ish.* Called once per record during the index walk; no
  order-sensitive side effects beyond logging / telemetry.
- *Cheap-ish.* On the hot index-build path; a slow predicate
  slows the walk linearly in record count.
- *Stable for the Reader's lifetime.* The library may memoize
  the matched-id set once the walk completes — don't mutate
  captures in ways that would retroactively change verdicts.
*/
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ngen{ namespace serialization{

/** @brief Eligibility predicate over a SerializationRecord's id
 *  string. The library invokes this once per record during the
 *  index walk and treats the returned bool as authoritative. */
using IdPredicate = std::function<bool(const std::string& id)>;

/** @brief The `:`/`.` convention these helpers were originally
 *  written against, kept as the default so a caller that has not
 *  yet said what delimits its ids reads them as it always did. */
constexpr std::string_view LEGACY_SEPARATORS = ":.";

/** @brief Split @p id into its segments on any character in
 *  @p separators.
 *
 *  The library has no segment convention of its own — whoever
 *  composes the ids says what delimits them, and the helpers below
 *  take the same parameter. Returns views into @p id, valid for as
 *  long as it is. Allocates, so it is for callers that want the
 *  whole split; the predicates below walk the id in place instead,
 *  being on the index-build path. */
inline std::vector<std::string_view> segments(std::string_view id,
                                              std::string_view separators = LEGACY_SEPARATORS) {
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (start <= id.size()) {
        const auto d   = id.find_first_of(separators, start);
        const auto end = (d == std::string_view::npos) ? id.size() : d;
        out.push_back(id.substr(start, end - start));
        if (d == std::string_view::npos) break;
        start = d + 1;
    }
    return out;
}

// ----- Stock helpers ------------------------------------------------

/** Match: the id equals @p target exactly. The default common
 *  case for restore-by-known-id. */
inline IdPredicate exact_id(std::string target) {
    return [t = std::move(target)](const std::string& id) {
        return id == t;
    };
}


/** Match: the id begins with @p prefix, and @p prefix ends where a
 *  segment does — at one of @p separators or at the end of the id.
 *  With separators `":."`, `"a"` matches `"a:x"` and `"a:x.0:y"`,
 *  `"a:x"` matches `"a:x.0:y"`, and neither matches `"a:xx"`.
 *
 *  Matches the entire segment, use stats_with for partial matches.
 *  With no separators provided, the prefix is exact_id. */
inline IdPredicate segment_prefix(std::string prefix,
                                  std::string separators = std::string(LEGACY_SEPARATORS)) {
    return [p = std::move(prefix), s = std::move(separators)](const std::string& id) {
        if (id.size() < p.size() || id.compare(0, p.size(), p) != 0) return false;
        return id.size() == p.size() || s.find(id[p.size()]) != std::string::npos;
    };
}

/** Match: @p segment appears as any @p separators-delimited token
 *  in the id. Exact-token match — `"key_1"` does not match
 *  `"key_10"`. */
inline IdPredicate contains_segment(std::string segment,
                                    std::string separators = std::string(LEGACY_SEPARATORS)) {
    return [s = std::move(segment), sep = std::move(separators)](const std::string& id) {
        std::size_t start = 0;
        while (start <= id.size()) {
            const auto d   = id.find_first_of(sep, start);
            const auto end = (d == std::string::npos) ? id.size() : d;
            if (id.compare(start, end - start, s) == 0) return true;
            if (d == std::string::npos) break;
            start = d + 1;
        }
        return false;
    };
}

/** Match: the @p n'th (zero-indexed) @p separators-delimited
 *  segment of the id equals @p value. Returns false if the id has
 *  fewer than @p n + 1 segments. Positions count in the view
 *  @p separators selects, so a coarser set indexes coarser
 *  segments -- for a scheme with a hierarchy, a depth. */
inline IdPredicate at_position(std::size_t n, std::string value,
                               std::string separators = std::string(LEGACY_SEPARATORS)) {
    return [n, v = std::move(value), sep = std::move(separators)](const std::string& id) {
        std::size_t start = 0;
        std::size_t seg   = 0;
        while (start <= id.size()) {
            const auto d   = id.find_first_of(sep, start);
            const auto end = (d == std::string::npos) ? id.size() : d;
            if (seg == n) {
                return id.compare(start, end - start, v) == 0;
            }
            if (d == std::string::npos) return false;
            start = d + 1;
            ++seg;
        }
        return false;
    };
}

/** Match: the id begins with the substring @p prefix. Escape
 *  hatch for ids that are not segment-structured. */
inline IdPredicate starts_with(std::string prefix) {
    return [p = std::move(prefix)](const std::string& id) {
        return id.size() >= p.size() &&
               id.compare(0, p.size(), p) == 0;
    };
}

// ----- Combinators --------------------------------------------------

/** All sub-predicates must be true. Short-circuits on the first
 *  false. */
inline IdPredicate all_of(std::vector<IdPredicate> preds) {
    return [p = std::move(preds)](const std::string& id) {
        for (const auto& f : p) if (!f(id)) return false;
        return true;
    };
}

/** Any sub-predicate true. Short-circuits on the first true. */
inline IdPredicate any_of(std::vector<IdPredicate> preds) {
    return [p = std::move(preds)](const std::string& id) {
        for (const auto& f : p) if (f(id)) return true;
        return false;
    };
}

/** Inverse of @p p. Named after `std::not_fn` from `<functional>`. */
inline IdPredicate not_fn(IdPredicate p) {
    return [inner = std::move(p)](const std::string& id) {
        return !inner(id);
    };
}

}}  // namespace ngen::serialization
