#pragma once

#include <aaf/edit/transaction.hpp>
#include <aaf/timeline/timeline.hpp>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace aaf::timeline::ops
{

/// Positions are in edit units of the track, measured from the start of its sequence (as projected).
/// Every operation edits the sequence inside the slot (unwrapping track-level effects; a slot holding a
/// single segment is first wrapped in a Sequence), then merges adjacent fillers, drops empty fillers and
/// recomputes the lengths of the sequence and of any track-level effects around it.

/// Splits the clip under `position` into two, adjusting the second part's StartTime, and returns the second part.
/// Filler is not split (it would be merged straight back).
[[nodiscard]] auto split(edit::Transaction& tx, ObjectId slot, std::int64_t position) -> Result<ObjectId>;

/// Rendered audio in Pro Tools files (`Rendered`): fades and sample-accurate edit frames that touch a clip being
/// lifted, deleted, moved or trimmed are first replaced with cuts (see `removeFade`), and a message for each is
/// appended to `warnings` when it is given. Splitting inside rendered audio, placing a clip next to it, and any edit
/// touching a rendered `region` are refused.

/// Replaces a rendered fade, crossfade or sample-accurate edit frame with a cut. Its length goes to the clips around
/// it from their media handles: half each for a crossfade (the earlier clip gets an odd unit), all of a fade to its
/// clip, and a seam frame to the clip before it, else after it. Fails if a handle is too short.
[[nodiscard]] auto removeFade(edit::Transaction& tx, ObjectId item, std::vector<std::string>* warnings = nullptr) -> Result<void>;

/// Replaces a segment with Filler of the same length (a transition is replaced by a cut at its midpoint, and a
/// rendered fade as `removeFade` does).
[[nodiscard]] auto lift(edit::Transaction& tx, ObjectId item, std::vector<std::string>* warnings = nullptr) -> Result<void>;

/// Removes a segment and closes the gap; transitions next to it become cuts.
[[nodiscard]] auto rippleDelete(edit::Transaction& tx, ObjectId item, std::vector<std::string>* warnings = nullptr) -> Result<void>;

enum class Edge : std::uint8_t {
    head,
    tail,
};

/// Moves an edge of a segment by `delta` edit units. A roll trim moves the edit point with the neighbour;
/// a ripple trim changes only this segment and shifts everything after it.
/// The edge ends up `delta` units from where it was, even when a rendered fade at that edge is first replaced with a cut.
[[nodiscard]] auto trim(edit::Transaction& tx, ObjectId item, Edge edge, std::int64_t delta, bool ripple, std::vector<std::string>* warnings = nullptr) -> Result<void>;

/// Places a detached segment at `position`, replacing whatever it overlaps (overwrite) or pushing it later (insert).
[[nodiscard]] auto place(edit::Transaction& tx, ObjectId slot, std::int64_t position, ObjectId segment, bool insert) -> Result<void>;

/// Creates a SourceClip of `length` referencing `sourceMob`'s slot `sourceSlot` from `sourceIn`, and places it.
[[nodiscard]] auto placeClip(edit::Transaction& tx, ObjectId slot, std::int64_t position, ObjectId sourceMob, std::uint32_t sourceSlot, std::int64_t sourceIn, std::int64_t length, bool insert) -> Result<ObjectId>;

/// Moves a segment to `position` on `toSlot` (which may be its own slot), leaving Filler behind (or closing the gap with `ripple`).
[[nodiscard]] auto move(edit::Transaction& tx, ObjectId item, ObjectId toSlot, std::int64_t position, bool ripple, std::vector<std::string>* warnings = nullptr) -> Result<void>;

/// Adds an empty picture or sound track to a mob and returns the new slot.
[[nodiscard]] auto addTrack(edit::Transaction& tx, ObjectId mob, TrackKind kind, const std::string& name) -> Result<ObjectId>;

/// Removes a track from its mob.
[[nodiscard]] auto removeTrack(edit::Transaction& tx, ObjectId slot) -> Result<void>;

/// Adds a DescriptiveMarker at `position` (in edit units of the mob's first timeline track), creating the marker track if
/// needed. `DescribedSlots` names the first picture track, as Avid does; other tools (OTIO) require it.
[[nodiscard]] auto addMarker(edit::Transaction& tx, ObjectId mob, std::int64_t position, const std::string& comment) -> Result<ObjectId>;

/// Calls `rewrite` with every attached NetworkLocator's URL and stores what it returns, if anything; returns the number
/// of URLs that changed.
[[nodiscard]] auto rewriteLocators(edit::Transaction& tx, const std::function<std::optional<std::string>(const std::string& url)>& rewrite) -> Result<std::size_t>;

/// Replaces `find` with `replace` in every NetworkLocator URL; returns the number of URLs that changed.
[[nodiscard]] auto relink(edit::Transaction& tx, const std::string& find, const std::string& replace) -> Result<std::size_t>;

struct SampleAccurateEditReport
{
    /// Frames replaced with a cut, their length going to the clip next to them (see `removeFade`).
    std::size_t cuts = 0;
    /// Frames replaced with filler: rendered regions, and frames whose neighbouring clip has too little media.
    std::size_t silenced = 0;
    /// Mobs deleted because nothing used them any more: the "Sample accurate edit" master mobs and the source mobs
    /// only they referenced.
    std::size_t mobsDeleted = 0;
    std::size_t essenceDeleted = 0;
};

/// Removes every clip whose source mob is named "Sample accurate edit" from every composition's tracks, whoever wrote
/// the file. Seams become cuts as `removeFade` makes them, and the rest (regions, and seams without enough media
/// handle) become filler. Then deletes the "Sample accurate edit" mobs nothing references any more, the mobs only
/// they reference, and those mobs' EssenceData.
[[nodiscard]] auto removeSampleAccurateEdits(edit::Transaction& tx) -> Result<SampleAccurateEditReport>;

struct FadeConversionReport
{
    /// Rendered fades replaced with a dissolve of the same length.
    std::size_t converted = 0;
    /// Replaced with a shorter dissolve, because the clips have too little media handle.
    std::size_t shortened = 0;
    /// Crossfades replaced with a cut, because the clips have too little handle for any dissolve.
    std::size_t cuts = 0;
    /// Left as rendered audio, because the clips have too little handle to cover it.
    std::size_t kept = 0;
    std::size_t mobsDeleted = 0;
    std::size_t essenceDeleted = 0;
    /// One line for each fade that was shortened, cut or kept, saying where it is.
    std::vector<std::string> notes;
};

/// Replaces Pro Tools' rendered fades and crossfades (`Rendered`) with Audio Dissolve transitions, as Media Composer
/// writes them, extending the clips into their media handles so that timing is unchanged. Each dissolve covers the
/// rendered fade if the handles allow, else the longest span within it they allow; a crossfade with no room for one
/// becomes a cut, and a fade that cannot be covered at all stays rendered. Fade-ins and fade-outs dissolve from and
/// to filler. Then deletes the "Fade" mobs nothing uses any more, as `removeSampleAccurateEdits` does. Does nothing
/// unless Pro Tools wrote the file.
[[nodiscard]] auto convertRenderedFades(edit::Transaction& tx) -> Result<FadeConversionReport>;

struct FadeRemovalReport
{
    /// Rendered fades and crossfades replaced with a cut, the clips taking their length from their media handles.
    std::size_t cuts = 0;
    /// Rendered fades whose clips had too little handle (the rest became filler), and rendered regions of fades.
    std::size_t silenced = 0;
    std::size_t mobsDeleted = 0;
    std::size_t essenceDeleted = 0;
    /// One line for each fade that left silence or could not be removed, saying where it is.
    std::vector<std::string> notes;
};

/// Removes Pro Tools' rendered fades (`Rendered`) from every composition, leaving the unfaded audio: a fade-out's
/// length goes to the clip before it, a fade-in's to the clip after, and a crossfade's half to each (the earlier clip
/// taking the odd unit), from their media handles; a crossfade whose handle on one side is short takes more from the
/// other. What the handles cannot cover becomes filler, as do rendered regions made of fades. Transitions are left
/// alone. Then deletes the "Fade" mobs nothing uses any more, as `removeSampleAccurateEdits` does. Does nothing
/// unless Pro Tools wrote the file.
[[nodiscard]] auto removeRenderedFades(edit::Transaction& tx) -> Result<FadeRemovalReport>;

/// Copies an object and everything it strongly references. Copied set elements keep their keys, which stay unique
/// because keys only need to be unique within their set.
[[nodiscard]] auto deepCopy(edit::Transaction& tx, ObjectId id) -> Result<ObjectId>;

}
