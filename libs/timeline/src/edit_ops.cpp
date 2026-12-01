#include "access.hpp"

#include <aaf/edit/operations.hpp>
#include <aaf/timeline/edit.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <set>

namespace aaf::timeline::ops
{

namespace
{

using detail::Access;
using detail::ClassFilter;
using detail::classifyRenderedRoles;
using detail::RenderedName;
using detail::renderedName;
using detail::RenderedProbe;
using detail::writtenByProTools;
using namespace literals;

constexpr int kMaxDepth = 16;

struct TrackRef
{
    ObjectId slot = kNoObject;
    ObjectId sequence = kNoObject;
    std::vector<ObjectId> wrappers;
};

struct Entry
{
    ObjectId id = kNoObject;
    bool transition = false;
    bool filler = false;
    /// A source clip, or single-input effects around one (see ClipChain).
    bool clip = false;
    /// Why the clip's length cannot be changed, if it cannot.
    std::string locked;
    std::int64_t start = 0;
    std::int64_t length = 0;
};

/// A source clip, or a chain of single-input effects around one, edited as one unit. A multichannel clip is an
/// audio channel combiner (possibly inside single-input effects) whose every input is such a chain: one source
/// clip per channel.
struct ClipChain
{
    /// Every OperationGroup in the unit: the effects from the track inwards, the channel combiner, and each
    /// channel's own effects. Empty for a plain source clip.
    std::vector<ObjectId> effects;
    /// The source clips, one per channel.
    std::vector<ObjectId> clips;
    /// Set when changing the length would change what the effects do: speed changes map clip time differently,
    /// and keyframe times are relative to the effect's length.
    std::string locked;
};

/// True for a VaryingValue whose control points all hold the same value, such as Pro Tools' clip gain on a clip
/// without gain changes: its effect does not depend on the segment's length.
auto isConstant(const Access& a, ObjectId varying) -> bool
{
    const auto points = a.children(varying, "VaryingValue", "PointList");
    if (points.empty())
    {
        return false;
    }
    const auto first = a.value(points.front(), "ControlPoint", "Value");
    return first && std::ranges::all_of(points, [&](ObjectId p) -> bool { return a.value(p, "ControlPoint", "Value") == first; });
}

auto collectChain(const Access& a, ObjectId node, bool allowCombiner, int depth, ClipChain& chain) -> bool
{
    if (depth >= kMaxDepth)
    {
        return false;
    }
    if (a.isA(node, "SourceClip"))
    {
        chain.clips.push_back(node);
        return true;
    }
    if (!a.isA(node, "OperationGroup"))
    {
        return false;
    }
    const auto inputs = a.children(node, "OperationGroup", "InputSegments");
    const bool combiner = allowCombiner && inputs.size() > 1 && a.isChannelCombiner(node);
    if (inputs.size() != 1 && !combiner)
    {
        return false;
    }
    const auto definition = a.weak(node, "OperationGroup", "Operation");
    const auto name = a.definitionName(definition);
    const auto warp = definition ? a.value(*definition, "OperationDefinition", "IsTimeWarp") : std::nullopt;
    if (chain.locked.empty() && warp && warp->is<bool>() && warp->as<bool>())
    {
        chain.locked = std::format("the clip has a speed change ({}), which cannot be trimmed or split yet", name.empty() ? "effect" : name);
    }
    const auto parameters = a.children(node, "OperationGroup", "Parameters");
    if (chain.locked.empty() && std::ranges::any_of(parameters, [&](ObjectId p) -> bool { return a.isA(p, "VaryingValue") && !isConstant(a, p); }))
    {
        chain.locked = std::format("the clip has keyframed effect parameters ({}), which cannot be trimmed or split yet", name.empty() ? "effect" : name);
    }
    chain.effects.push_back(node);
    return std::ranges::all_of(inputs, [&](ObjectId input) -> bool { return collectChain(a, input, allowCombiner && !combiner, depth + 1, chain); });
}

auto clipChain(const Access& a, ObjectId id) -> std::optional<ClipChain>
{
    ClipChain chain;
    if (!collectChain(a, id, true, 0, chain))
    {
        return std::nullopt;
    }
    return chain;
}

/// The source clips that decide where a segment's material comes from: itself, or the clips inside its effects
/// (one per channel for a multichannel clip).
auto sourceClipsOf(const Access& a, ObjectId id) -> std::vector<ObjectId>
{
    const auto chain = clipChain(a, id);
    return chain ? chain->clips : std::vector<ObjectId>{ id };
}

auto pidOf(const Access& a, std::string_view cls, std::string_view name) -> Result<std::uint16_t>
{
    const auto* def = a.model_.findProperty(cls, name);
    if (def == nullptr || def->pid == 0)
    {
        return fail(Errc::not_found, std::format("the model has no {}.{}", cls, name));
    }
    return def->pid;
}

template <typename T>
auto propagate(const Result<T>& r) -> std::unexpected<Error>
{
    return std::unexpected(r.error());
}

auto lengthOf(const Access& a, ObjectId id) -> std::int64_t
{
    return a.integer(id, "Component", "Length").value_or(0);
}

auto setInt(edit::Transaction& tx, ObjectId id, std::string_view cls, std::string_view name, std::int64_t value) -> Result<void>
{
    const Access a(tx.document());
    auto pid = pidOf(a, cls, name);
    if (!pid)
    {
        return propagate(pid);
    }
    return edit::setProperty(tx, id, *pid, Value(value));
}

auto setLength(edit::Transaction& tx, ObjectId id, std::int64_t length) -> Result<void>
{
    return setInt(tx, id, "Component", "Length", length);
}

/// Sets a segment's length; for a clip inside effects, the effects and the clip all get the new length, and for a
/// multichannel clip, every channel does.
auto setSegmentLength(edit::Transaction& tx, ObjectId id, std::int64_t length) -> Result<void>
{
    const Access a(tx.document());
    const auto chain = clipChain(a, id);
    if (!chain || chain->effects.empty())
    {
        return setLength(tx, id, length);
    }
    if (!chain->locked.empty())
    {
        return fail(Errc::unsupported, chain->locked);
    }
    for (const auto* parts : { &chain->effects, &chain->clips })
    {
        for (const auto part : *parts)
        {
            if (auto r = setLength(tx, part, length); !r)
            {
                return r;
            }
        }
    }
    return {};
}

/// Copies the DataDefinition weak reference of `from` onto `to`.
auto copyDataDefinition(edit::Transaction& tx, ObjectId from, ObjectId to) -> Result<void>
{
    const Access a(tx.document());
    auto pid = pidOf(a, "Component", "DataDefinition");
    if (!pid)
    {
        return propagate(pid);
    }
    const auto* p = tx.document().object(from).find(*pid);
    if (p == nullptr)
    {
        return fail(Errc::invalid_argument, "the track has no data definition");
    }
    auto copy = *p;
    auto& target = tx.touch(to);
    std::erase_if(target.properties, [&](const Property& x) -> bool { return x.pid == copy.pid; });
    target.properties.push_back(std::move(copy));
    return {};
}

auto components(const Access& a, ObjectId sequence) -> std::vector<ObjectId>
{
    return a.children(sequence, "Sequence", "Components");
}

auto entries(const Access& a, ObjectId sequence) -> std::vector<Entry>
{
    std::vector<Entry> out;
    std::int64_t cursor = 0;
    for (const auto id : components(a, sequence))
    {
        const auto chain = clipChain(a, id);
        Entry e{ id, a.isA(id, "Transition"), a.isA(id, "Filler"), chain.has_value(), chain ? chain->locked : std::string{}, cursor, lengthOf(a, id) };
        if (e.transition)
        {
            e.start = cursor - e.length;
            cursor -= e.length;
        }
        else
        {
            cursor += e.length;
        }
        out.push_back(e);
    }
    return out;
}

auto total(const std::vector<Entry>& list) -> std::int64_t
{
    std::int64_t sum = 0;
    for (const auto& e : list)
    {
        sum += e.transition ? -e.length : e.length;
    }
    return sum;
}

auto openTrack(edit::Transaction& tx, ObjectId slot) -> Result<TrackRef>
{
    const auto& doc = tx.document();
    const Access a(doc);
    if (slot >= doc.objectCount() || !a.isA(slot, "MobSlot") || !doc.isAttached(slot))
    {
        return fail(Errc::invalid_argument, std::format("object {} is not a track", slot));
    }
    if (a.isA(slot, "EventMobSlot"))
    {
        return fail(Errc::invalid_argument, "marker tracks are edited with the marker operations");
    }
    const auto segment = a.child(slot, "MobSlot", "Segment");
    if (!segment)
    {
        return fail(Errc::invalid_argument, "the track has no segment");
    }
    TrackRef track{ slot, *segment, {} };
    for (int depth = 0; depth < kMaxDepth && a.isA(track.sequence, "OperationGroup"); ++depth)
    {
        const auto inputs = a.children(track.sequence, "OperationGroup", "InputSegments");
        if (inputs.empty())
        {
            break;
        }
        track.wrappers.push_back(track.sequence);
        track.sequence = inputs.front();
    }
    if (a.isA(track.sequence, "Sequence"))
    {
        return track;
    }
    if (!a.isA(track.sequence, "SourceClip") && !a.isA(track.sequence, "Filler"))
    {
        return fail(Errc::unsupported, std::format("tracks holding a {} cannot be edited", a.className(track.sequence)));
    }
    const auto content = track.sequence;
    auto sequence = edit::createObject(tx, a.model_.findClassByName("Sequence")->id);
    if (!sequence)
    {
        return propagate(sequence);
    }
    auto componentsPid = pidOf(a, "Sequence", "Components");
    auto segmentPid = pidOf(a, "MobSlot", "Segment");
    auto inputsPid = pidOf(a, "OperationGroup", "InputSegments");
    if (!componentsPid || !segmentPid || !inputsPid)
    {
        return fail(Errc::not_found, "the model lacks Sequence or MobSlot properties");
    }
    const auto length = lengthOf(a, content);
    for (const auto& r : { copyDataDefinition(tx, content, *sequence), edit::ensureCollection(tx, *sequence, *componentsPid), setLength(tx, *sequence, length) })
    {
        if (!r)
        {
            return propagate(r);
        }
    }
    if (track.wrappers.empty())
    {
        if (auto r = edit::setStrongRef(tx, slot, *segmentPid, *sequence); !r)
        {
            return propagate(r);
        }
    }
    else
    {
        auto removed = edit::removeFromCollection(tx, track.wrappers.back(), *inputsPid, 0);
        if (!removed)
        {
            return propagate(removed);
        }
        if (auto r = edit::insertIntoCollection(tx, track.wrappers.back(), *inputsPid, 0, *sequence); !r)
        {
            return propagate(r);
        }
    }
    if (auto r = edit::insertIntoCollection(tx, *sequence, *componentsPid, 0, content); !r)
    {
        return propagate(r);
    }
    track.sequence = *sequence;
    return track;
}

/// Finds the track and index of a component that sits directly in a track's sequence.
auto locate(edit::Transaction& tx, ObjectId item) -> Result<std::pair<TrackRef, std::size_t>>
{
    const auto& doc = tx.document();
    const Access a(doc);
    if (item >= doc.objectCount() || !doc.isAttached(item))
    {
        return fail(Errc::invalid_argument, std::format("object {} is not on a track", item));
    }
    const auto parent = doc.object(item).parent;
    ObjectId slot = kNoObject;
    if (a.isA(item, "Segment") && a.isA(parent, "MobSlot"))
    {
        slot = parent;
    }
    else if (a.isA(parent, "Sequence"))
    {
        ObjectId node = doc.object(parent).parent;
        for (int depth = 0; depth < kMaxDepth && node != kNoObject && a.isA(node, "OperationGroup"); ++depth)
        {
            node = doc.object(node).parent;
        }
        if (node != kNoObject && a.isA(node, "MobSlot"))
        {
            slot = node;
        }
    }
    if (slot == kNoObject)
    {
        return fail(Errc::unsupported, "only items placed directly on a track can be edited here");
    }
    auto track = openTrack(tx, slot);
    if (!track)
    {
        return propagate(track);
    }
    const auto list = components(a, track->sequence);
    const auto it = std::ranges::find(list, item);
    if (it == list.end())
    {
        return fail(Errc::unsupported, "only items placed directly on a track can be edited here");
    }
    return std::pair{ *track, static_cast<std::size_t>(it - list.begin()) };
}

auto insertAt(edit::Transaction& tx, const TrackRef& track, std::size_t index, ObjectId object) -> Result<void>
{
    const Access a(tx.document());
    auto pid = pidOf(a, "Sequence", "Components");
    if (!pid)
    {
        return propagate(pid);
    }
    return edit::insertIntoCollection(tx, track.sequence, *pid, index, object);
}

auto removeAt(edit::Transaction& tx, const TrackRef& track, std::size_t index) -> Result<ObjectId>
{
    const Access a(tx.document());
    auto pid = pidOf(a, "Sequence", "Components");
    if (!pid)
    {
        return propagate(pid);
    }
    return edit::removeFromCollection(tx, track.sequence, *pid, index);
}

auto makeFiller(edit::Transaction& tx, const TrackRef& track, std::int64_t length) -> Result<ObjectId>
{
    const Access a(tx.document());
    auto filler = edit::createObject(tx, a.model_.findClassByName("Filler")->id);
    if (!filler)
    {
        return filler;
    }
    if (auto r = copyDataDefinition(tx, track.sequence, *filler); !r)
    {
        return propagate(r);
    }
    if (auto r = setLength(tx, *filler, length); !r)
    {
        return propagate(r);
    }
    return filler;
}

auto normalize(edit::Transaction& tx, const TrackRef& track) -> Result<void>
{
    const Access a(tx.document());
    bool changed = true;
    while (changed)
    {
        changed = false;
        const auto list = entries(a, track.sequence);
        for (std::size_t i = 0; i < list.size(); ++i)
        {
            if (list[i].filler && list[i].length == 0)
            {
                if (auto r = removeAt(tx, track, i); !r)
                {
                    return propagate(r);
                }
                changed = true;
                break;
            }
            if (i + 1 < list.size() && list[i].filler && list[i + 1].filler)
            {
                if (auto r = setLength(tx, list[i].id, list[i].length + list[i + 1].length); !r)
                {
                    return r;
                }
                if (auto r = removeAt(tx, track, i + 1); !r)
                {
                    return propagate(r);
                }
                changed = true;
                break;
            }
        }
    }
    const auto length = total(entries(a, track.sequence));
    if (auto r = setLength(tx, track.sequence, length); !r)
    {
        return r;
    }
    for (const auto wrapper : track.wrappers)
    {
        if (auto r = setLength(tx, wrapper, length); !r)
        {
            return r;
        }
    }
    return {};
}

auto adjustStart(edit::Transaction& tx, ObjectId segment, std::int64_t delta) -> Result<void>
{
    const Access a(tx.document());
    for (const auto clip : sourceClipsOf(a, segment))
    {
        const auto start = a.integer(clip, "SourceClip", "StartTime").value_or(0) + delta;
        if (start < 0)
        {
            return fail(Errc::invalid_argument, "the edit would move the clip before the start of its source");
        }
        if (auto r = setInt(tx, clip, "SourceClip", "StartTime", start); !r)
        {
            return r;
        }
    }
    return {};
}

/// Length of the source slot a clip refers to, when it can be determined.
auto sourceLength(const Access& a, ObjectId clip) -> std::optional<std::int64_t>
{
    const auto id = a.value(clip, "SourceReference", "SourceID");
    if (!id || !id->is<MobId>() || id->as<MobId>() == MobId{})
    {
        return std::nullopt;
    }
    const auto slotId = a.integer(clip, "SourceReference", "SourceMobSlotID");
    for (std::size_t i = 0; i < a.doc_.objectCount(); ++i)
    {
        if (!a.isA(i, "Mob") || a.value(i, "Mob", "MobID") != *id)
        {
            continue;
        }
        for (const auto slot : a.children(i, "Mob", "Slots"))
        {
            if (a.integer(slot, "MobSlot", "SlotID") == slotId)
            {
                const auto segment = a.child(slot, "MobSlot", "Segment");
                return segment ? a.integer(*segment, "Component", "Length") : std::nullopt;
            }
        }
    }
    return std::nullopt;
}

auto checkWithinSource(const Access& a, ObjectId segment) -> Result<void>
{
    for (const auto clip : sourceClipsOf(a, segment))
    {
        if (!a.isA(clip, "SourceClip"))
        {
            continue;
        }
        const auto available = sourceLength(a, clip);
        const auto end = a.integer(clip, "SourceClip", "StartTime").value_or(0) + lengthOf(a, clip);
        if (available && end > *available)
        {
            return fail(Errc::invalid_argument, std::format("the clip would extend past the end of its source ({} units)", *available));
        }
    }
    return {};
}

/// Replaces the transition at `index` with a cut at its midpoint.
auto cutTransition(edit::Transaction& tx, const TrackRef& track, std::size_t index) -> Result<void>
{
    const Access a(tx.document());
    const auto list = entries(a, track.sequence);
    if (index == 0 || index + 1 >= list.size() || list[index - 1].transition || list[index + 1].transition)
    {
        return fail(Errc::unsupported, "the transition is not between two segments");
    }
    const auto length = list[index].length;
    const auto half = length / 2;
    const auto& previous = list[index - 1];
    const auto& next = list[index + 1];
    if (previous.length < length - half || next.length < half)
    {
        return fail(Errc::invalid_argument, "the segments around the transition are too short");
    }
    if (auto r = setSegmentLength(tx, previous.id, previous.length - (length - half)); !r)
    {
        return r;
    }
    if (auto r = setSegmentLength(tx, next.id, next.length - half); !r)
    {
        return r;
    }
    if (next.clip)
    {
        if (auto r = adjustStart(tx, next.id, half); !r)
        {
            return r;
        }
    }
    auto removed = removeAt(tx, track, index);
    return removed ? Result<void>{} : propagate(removed);
}

auto renderedNameOf(const Access& a, const Projector& projector, ObjectId id) -> RenderedName
{
    const auto chain = clipChain(a, id);
    if (!chain || chain->clips.empty())
    {
        return RenderedName::none;
    }
    const auto mobId = a.value(chain->clips.front(), "SourceReference", "SourceID");
    if (!mobId || !mobId->is<MobId>())
    {
        return RenderedName::none;
    }
    const auto mob = projector.findMob(mobId->as<MobId>());
    return mob ? renderedName(a.string(*mob, "Mob", "Name")) : RenderedName::none;
}

/// The `Rendered` role of each entry of a sequence; all `none` unless Pro Tools wrote the file.
auto renderedRoles(const Document& doc, const std::vector<Entry>& list) -> std::vector<Rendered>
{
    if (!writtenByProTools(doc))
    {
        std::vector<Rendered> none(list.size(), Rendered::none);
        return none;
    }
    const Access a(doc);
    const Projector projector(doc);
    std::vector<RenderedProbe> probes;
    probes.reserve(list.size());
    for (const auto& e : list)
    {
        probes.push_back({ e.clip ? renderedNameOf(a, projector, e.id) : RenderedName::none, e.clip, e.start, e.length });
    }
    return classifyRenderedRoles(probes);
}

auto describe(Rendered role) -> std::string_view
{
    switch (role)
    {
        case Rendered::crossfade:
            return "crossfade";
        case Rendered::fadeIn:
            return "fade-in";
        case Rendered::fadeOut:
            return "fade-out";
        case Rendered::seam:
            return "sample-accurate edit frame";
        case Rendered::region:
            return "rendered audio";
        case Rendered::none:
            break;
    }
    return "segment";
}

constexpr std::string_view kRegionRefusal = "Pro Tools rendered this audio across several frames (it may contain whole short clips), so it cannot be edited";

struct CutPlan
{
    Rendered role = Rendered::none;
    /// Units given to the clip before (its tail) and after (its head).
    std::int64_t before = 0;
    std::int64_t after = 0;
};

/// How the rendered fade or seam at `index` becomes a cut: half to each side of a crossfade (the earlier clip gets
/// the odd unit), all of a fade to its clip, and a seam frame to the clip before it (else after it).
auto planCut(const std::vector<Entry>& list, const std::vector<Rendered>& roles, std::size_t index) -> Result<CutPlan>
{
    CutPlan plan{ roles.at(index) };
    if (plan.role == Rendered::none)
    {
        return fail(Errc::invalid_argument, "the segment is not a rendered fade");
    }
    if (plan.role == Rendered::region)
    {
        return fail(Errc::unsupported, std::string(kRegionRefusal));
    }
    const auto length = list[index].length;
    const bool hasBefore = index > 0 && list[index - 1].clip && roles[index - 1] == Rendered::none;
    switch (plan.role)
    {
        case Rendered::crossfade:
            plan.after = length / 2;
            plan.before = length - plan.after;
            break;
        case Rendered::fadeOut:
            plan.before = length;
            break;
        case Rendered::fadeIn:
            plan.after = length;
            break;
        default:
            (hasBefore ? plan.before : plan.after) = length;
            break;
    }
    return plan;
}

/// Why `plan` cannot be applied to the entry at `index` without changing anything, or empty if it can.
auto cutProblem(const Access& a, const std::vector<Entry>& list, std::size_t index, const CutPlan& plan) -> std::string
{
    if (plan.before > 0)
    {
        const auto& previous = list[index - 1];
        if (!previous.locked.empty())
        {
            return previous.locked;
        }
        for (const auto clip : sourceClipsOf(a, previous.id))
        {
            const auto available = a.isA(clip, "SourceClip") ? sourceLength(a, clip) : std::nullopt;
            if (available && a.integer(clip, "SourceClip", "StartTime").value_or(0) + lengthOf(a, clip) + plan.before > *available)
            {
                return "the clip before it has too little media after its end";
            }
        }
    }
    if (plan.after > 0)
    {
        const auto& next = list[index + 1];
        if (!next.locked.empty())
        {
            return next.locked;
        }
        for (const auto clip : sourceClipsOf(a, next.id))
        {
            if (a.integer(clip, "SourceClip", "StartTime").value_or(0) < plan.after)
            {
                return "the clip after it has too little media before its start";
            }
        }
    }
    return {};
}

/// Replaces the rendered fade or seam at `index` with a cut, as `plan` says. `list` must be current. The timing of
/// everything else is unchanged.
auto applyCut(edit::Transaction& tx, const TrackRef& track, const std::vector<Entry>& list, std::size_t index, const CutPlan& plan, std::vector<std::string>* warnings) -> Result<void>
{
    const Access a(tx.document());
    const auto failure = [&](const Error& e) -> std::unexpected<Error> {
        return fail(e.code, std::format("the {} cannot be replaced by a cut: {}", describe(plan.role), e.message));
    };
    if (plan.before > 0)
    {
        const auto& previous = list[index - 1];
        if (auto r = setSegmentLength(tx, previous.id, previous.length + plan.before); !r)
        {
            return failure(r.error());
        }
        if (auto r = checkWithinSource(a, previous.id); !r)
        {
            return failure(r.error());
        }
    }
    if (plan.after > 0)
    {
        const auto& next = list[index + 1];
        if (auto r = setSegmentLength(tx, next.id, next.length + plan.after); !r)
        {
            return failure(r.error());
        }
        if (auto r = adjustStart(tx, next.id, -plan.after); !r)
        {
            return failure(r.error());
        }
    }
    if (auto removed = removeAt(tx, track, index); !removed)
    {
        return propagate(removed);
    }
    if (warnings != nullptr)
    {
        warnings->push_back(std::format("Replaced a rendered {} with a cut.", describe(plan.role)));
    }
    return {};
}

/// Replaces the rendered fade or seam at `index` with a cut (see `planCut`).
auto renderedToCut(edit::Transaction& tx, const TrackRef& track, std::size_t index, std::vector<std::string>* warnings) -> Result<void>
{
    const Access a(tx.document());
    const auto list = entries(a, track.sequence);
    auto plan = planCut(list, renderedRoles(tx.document(), list), index);
    if (!plan)
    {
        return propagate(plan);
    }
    return applyCut(tx, track, list, index, *plan, warnings);
}

/// Replaces rendered fades or seams at the head and/or tail of the clip at `index` with cuts (see `renderedToCut`),
/// and returns the clip's new index.
auto absorbRendered(edit::Transaction& tx, const TrackRef& track, std::size_t index, bool head, bool tail, std::vector<std::string>* warnings) -> Result<std::size_t>
{
    const Access a(tx.document());
    for (int guard = 0; guard < 4; ++guard)
    {
        const auto list = entries(a, track.sequence);
        const auto roles = renderedRoles(tx.document(), list);
        if (roles.at(index) != Rendered::none)
        {
            return fail(Errc::unsupported, roles[index] == Rendered::region ? std::string(kRegionRefusal) : std::format("this is a rendered {}: lift it to replace it with a cut", describe(roles[index])));
        }
        if (tail && index + 1 < list.size() && roles[index + 1] != Rendered::none)
        {
            if (auto r = renderedToCut(tx, track, index + 1, warnings); !r)
            {
                return propagate(r);
            }
            continue;
        }
        if (head && index > 0 && roles[index - 1] != Rendered::none)
        {
            if (auto r = renderedToCut(tx, track, index - 1, warnings); !r)
            {
                return propagate(r);
            }
            --index;
            continue;
        }
        return index;
    }
    return index;
}

/// Makes a cut at `position` and returns the index of the first component at or after it.
auto cutAt(edit::Transaction& tx, const TrackRef& track, std::int64_t position) -> Result<std::size_t>
{
    const Access a(tx.document());
    if (position < 0)
    {
        return fail(Errc::invalid_argument, "positions cannot be negative");
    }
    auto list = entries(a, track.sequence);
    const auto end = total(list);
    if (position >= end)
    {
        if (position > end)
        {
            auto filler = makeFiller(tx, track, position - end);
            if (!filler)
            {
                return propagate(filler);
            }
            if (auto r = insertAt(tx, track, list.size(), *filler); !r)
            {
                return propagate(r);
            }
            return list.size() + 1;
        }
        return list.size();
    }
    for (const auto& e : list)
    {
        if (e.transition && position > e.start && position < e.start + e.length)
        {
            return fail(Errc::invalid_argument, "the position is inside a transition");
        }
    }
    for (std::size_t i = 0; i < list.size(); ++i)
    {
        const auto& e = list[i];
        if (e.transition)
        {
            continue;
        }
        if (position == e.start)
        {
            return i > 0 && list[i - 1].transition ? i - 1 : i;
        }
        if (position > e.start && position < e.start + e.length)
        {
            if (!e.clip && !e.filler)
            {
                return fail(Errc::unsupported, std::format("a {} cannot be split", a.className(e.id)));
            }
            if (!e.locked.empty())
            {
                return fail(Errc::unsupported, e.locked);
            }
            if (const auto role = renderedRoles(tx.document(), list).at(i); role != Rendered::none)
            {
                return fail(Errc::unsupported, std::format("a rendered {} cannot be split", describe(role)));
            }
            auto right = deepCopy(tx, e.id);
            if (!right)
            {
                return propagate(right);
            }
            const auto left = position - e.start;
            for (const auto& r : { setSegmentLength(tx, e.id, left), setSegmentLength(tx, *right, e.length - left) })
            {
                if (!r)
                {
                    return propagate(r);
                }
            }
            if (e.clip)
            {
                if (auto r = adjustStart(tx, *right, left); !r)
                {
                    return propagate(r);
                }
            }
            if (auto r = insertAt(tx, track, i + 1, *right); !r)
            {
                return propagate(r);
            }
            return i + 1;
        }
    }
    return list.size();
}

auto sameDataDefinition(const Access& a, ObjectId x, ObjectId y) -> bool
{
    const auto kx = a.weakKey(x, "Component", "DataDefinition");
    const auto ky = a.weakKey(y, "Component", "DataDefinition");
    if (!kx || !ky)
    {
        return false;
    }
    if (*kx == *ky)
    {
        return true;
    }
    const Projector projector(a.doc_);
    const auto kind = projector.trackKindOf(x);
    return (kind == TrackKind::picture || kind == TrackKind::sound) && kind == projector.trackKindOf(y);
}

auto findDataDefinition(const Access& a, std::initializer_list<Auid> preferred, std::string_view nameHint) -> std::optional<ObjectId>
{
    const auto& doc = a.doc_;
    std::optional<ObjectId> byName;
    for (const auto& wanted : preferred)
    {
        for (std::size_t i = 0; i < doc.objectCount(); ++i)
        {
            if (a.isA(i, "DataDefinition") && doc.isAttached(i))
            {
                const auto id = a.value(i, "DefinitionObject", "Identification");
                if (id && id->is<Auid>() && id->as<Auid>() == wanted)
                {
                    return i;
                }
            }
        }
    }
    for (std::size_t i = 0; i < doc.objectCount() && !byName; ++i)
    {
        if (a.isA(i, "DataDefinition") && doc.isAttached(i) && a.string(i, "DefinitionObject", "Name").contains(nameHint))
        {
            byName = i;
        }
    }
    return byName;
}

auto firstTimelineRate(const Access& a, ObjectId mob) -> Rational
{
    for (const auto slot : a.children(mob, "Mob", "Slots"))
    {
        if (const auto rate = a.rational(slot, "TimelineMobSlot", "EditRate"))
        {
            return *rate;
        }
    }
    return { 25, 1 };
}

auto nextSlotId(const Access& a, ObjectId mob) -> std::uint32_t
{
    std::int64_t highest = 0;
    for (const auto slot : a.children(mob, "Mob", "Slots"))
    {
        highest = std::max(highest, a.integer(slot, "MobSlot", "SlotID").value_or(0));
    }
    return static_cast<std::uint32_t>(highest + 1);
}

auto rateValue(const Rational& r) -> Value
{
    return Value(Value::Record{ { "Numerator", "Denominator" }, { Value(r.numerator()), Value(r.denominator()) } });
}

}

auto deepCopy(edit::Transaction& tx, ObjectId id) -> Result<ObjectId>
{
    const auto& doc = tx.document();
    if (id >= doc.objectCount())
    {
        return fail(Errc::invalid_argument, std::format("object {} does not exist", id));
    }
    const auto source = doc.object(id);
    auto copy = edit::createObject(tx, source.classId);
    if (!copy)
    {
        return copy;
    }
    for (const auto& p : source.properties)
    {
        if (const auto* strong = std::get_if<StrongRefProperty>(&p.payload))
        {
            auto child = deepCopy(tx, strong->object);
            if (!child)
            {
                return child;
            }
            if (auto r = edit::setStrongRef(tx, *copy, p.pid, *child); !r)
            {
                return propagate(r);
            }
        }
        else if (std::holds_alternative<StrongRefVectorProperty>(p.payload) || std::holds_alternative<StrongRefSetProperty>(p.payload))
        {
            const auto* vector = std::get_if<StrongRefVectorProperty>(&p.payload);
            const auto& objects = vector ? vector->objects : std::get<StrongRefSetProperty>(p.payload).objects;
            if (auto r = edit::ensureCollection(tx, *copy, p.pid); !r)
            {
                return propagate(r);
            }
            for (std::size_t i = 0; i < objects.size(); ++i)
            {
                auto child = deepCopy(tx, objects[i]);
                if (!child)
                {
                    return child;
                }
                if (auto r = edit::insertIntoCollection(tx, *copy, p.pid, i, *child); !r)
                {
                    return propagate(r);
                }
            }
        }
        else
        {
            tx.touch(*copy).properties.push_back(p);
        }
    }
    return copy;
}

auto split(edit::Transaction& tx, ObjectId slot, std::int64_t position) -> Result<ObjectId>
{
    auto track = openTrack(tx, slot);
    if (!track)
    {
        return propagate(track);
    }
    const Access a(tx.document());
    const auto before = entries(a, track->sequence);
    const bool inside = std::ranges::any_of(before, [&](const Entry& e) -> bool { return !e.transition && !e.filler && position > e.start && position < e.start + e.length; });
    if (!inside)
    {
        return fail(Errc::invalid_argument, "there is no clip to split at that position");
    }
    auto index = cutAt(tx, *track, position);
    if (!index)
    {
        return propagate(index);
    }
    const auto right = components(a, track->sequence).at(*index);
    if (auto r = normalize(tx, *track); !r)
    {
        return propagate(r);
    }
    return right;
}

auto removeFade(edit::Transaction& tx, ObjectId item, std::vector<std::string>* warnings) -> Result<void>
{
    auto found = locate(tx, item);
    if (!found)
    {
        return propagate(found);
    }
    auto& [track, index] = *found;
    if (auto r = renderedToCut(tx, track, index, warnings); !r)
    {
        return r;
    }
    return normalize(tx, track);
}

namespace
{

/// The sequence an operation on `slot` would edit, if the slot already holds one (see `openTrack`).
auto existingSequence(const Access& a, ObjectId slot) -> std::optional<ObjectId>
{
    if (a.isA(slot, "EventMobSlot"))
    {
        return std::nullopt;
    }
    auto segment = a.child(slot, "MobSlot", "Segment");
    for (int depth = 0; segment && depth < kMaxDepth && a.isA(*segment, "OperationGroup"); ++depth)
    {
        const auto inputs = a.children(*segment, "OperationGroup", "InputSegments");
        if (inputs.empty())
        {
            return std::nullopt;
        }
        segment = inputs.front();
    }
    return segment && a.isA(*segment, "Sequence") ? segment : std::nullopt;
}

auto replaceWithFiller(edit::Transaction& tx, const TrackRef& track, std::size_t index, std::int64_t length) -> Result<void>
{
    if (auto removed = removeAt(tx, track, index); !removed)
    {
        return propagate(removed);
    }
    auto filler = makeFiller(tx, track, length);
    if (!filler)
    {
        return propagate(filler);
    }
    return insertAt(tx, track, index, *filler);
}

auto removeSampleAccurateEditsFrom(edit::Transaction& tx, const TrackRef& track, const Projector& projector, SampleAccurateEditReport& report) -> Result<void>
{
    const Access a(tx.document());
    const auto initial = entries(a, track.sequence);
    std::vector<RenderedProbe> probes;
    probes.reserve(initial.size());
    for (const auto& e : initial)
    {
        probes.push_back({ e.clip ? renderedNameOf(a, projector, e.id) : RenderedName::none, e.clip, e.start, e.length });
    }
    const auto roles = classifyRenderedRoles(probes);
    bool changed = false;
    for (std::size_t i = 0; i < initial.size(); ++i)
    {
        if (probes[i].name == RenderedName::seam && roles[i] == Rendered::region)
        {
            if (auto r = replaceWithFiller(tx, track, i, initial[i].length); !r)
            {
                return r;
            }
            ++report.silenced;
            changed = true;
        }
    }
    for (std::size_t i = initial.size(); i-- > 0;)
    {
        if (probes[i].name != RenderedName::seam || roles[i] != Rendered::seam)
        {
            continue;
        }
        const auto list = entries(a, track.sequence);
        auto plan = planCut(list, roles, i);
        if (!plan)
        {
            return propagate(plan);
        }
        if (cutProblem(a, list, i, *plan).empty())
        {
            if (auto r = applyCut(tx, track, list, i, *plan, nullptr); !r)
            {
                return r;
            }
            ++report.cuts;
        }
        else
        {
            if (auto r = replaceWithFiller(tx, track, i, list[i].length); !r)
            {
                return r;
            }
            ++report.silenced;
        }
        changed = true;
    }
    return changed ? normalize(tx, track) : Result<void>{};
}

auto owningMob(const Access& a, ObjectId id) -> std::optional<ObjectId>
{
    for (int depth = 0; id != kNoObject && depth < 256; ++depth)
    {
        if (a.isA(id, "Mob"))
        {
            return id;
        }
        id = a.doc_.object(id).parent;
    }
    return std::nullopt;
}

struct DeletionCounts
{
    std::size_t mobs = 0;
    std::size_t essence = 0;
};

/// Deletes the mobs (other than compositions) named as rendered audio of kind `kind` that nothing outside the
/// deleted set references, the mobs that only deleted mobs reference, and their EssenceData.
auto deleteUnusedRenderedMobs(edit::Transaction& tx, RenderedName kind, DeletionCounts& report) -> Result<void>
{
    const auto& doc = tx.document();
    const Access a(doc);
    const ClassFilter isMob(doc, "Mob");
    const ClassFilter isReference(doc, "SourceReference");
    const ClassFilter isComposition(doc, "CompositionMob");
    const ClassFilter isEssence(doc, "EssenceData");
    std::map<MobId, ObjectId> mobs;
    for (ObjectId i = 0; i < doc.objectCount(); ++i)
    {
        if (isMob(i) && doc.isAttached(i))
        {
            if (const auto id = a.value(i, "Mob", "MobID"); id && id->is<MobId>())
            {
                mobs.emplace(id->as<MobId>(), i);
            }
        }
    }
    std::map<ObjectId, std::set<std::optional<ObjectId>>> referrers;
    const auto addReferrer = [&](ObjectId from, const std::optional<Value>& target) -> void {
        if (!target || !target->is<MobId>())
        {
            return;
        }
        if (const auto it = mobs.find(target->as<MobId>()); it != mobs.end())
        {
            referrers[it->second].insert(owningMob(a, from));
        }
    };
    for (ObjectId i = 0; i < doc.objectCount(); ++i)
    {
        if (!doc.isAttached(i))
        {
            continue;
        }
        if (isReference(i))
        {
            addReferrer(i, a.value(i, "SourceReference", "SourceID"));
        }
        else if (isComposition(i))
        {
            addReferrer(i, a.value(i, "CompositionMob", "Rendering"));
        }
    }
    std::set<ObjectId> doomed;
    const auto unused = [&](ObjectId mob) -> bool {
        const auto it = referrers.find(mob);
        return it == referrers.end() || std::ranges::all_of(it->second, [&](const std::optional<ObjectId>& from) -> bool { return from && (*from == mob || doomed.contains(*from)); });
    };
    for (const auto& [id, mob] : mobs)
    {
        if (!isComposition(mob) && renderedName(a.string(mob, "Mob", "Name")) == kind && unused(mob))
        {
            doomed.insert(mob);
        }
    }
    for (bool grew = !doomed.empty(); grew;)
    {
        grew = false;
        for (const auto& [mob, from] : referrers)
        {
            const bool fromDoomed = std::ranges::any_of(from, [&](const std::optional<ObjectId>& f) -> bool { return f && doomed.contains(*f); });
            if (!doomed.contains(mob) && fromDoomed && unused(mob))
            {
                doomed.insert(mob);
                grew = true;
            }
        }
    }
    std::set<MobId> doomedIds;
    for (const auto& [id, mob] : mobs)
    {
        if (doomed.contains(mob))
        {
            doomedIds.insert(id);
        }
    }
    for (ObjectId i = 0; i < doc.objectCount(); ++i)
    {
        if (!isEssence(i) || !doc.isAttached(i))
        {
            continue;
        }
        if (const auto id = a.value(i, "EssenceData", "MobID"); id && id->is<MobId>() && doomedIds.contains(id->as<MobId>()))
        {
            if (auto r = edit::deleteObject(tx, i); !r)
            {
                return r;
            }
            ++report.essence;
        }
    }
    for (const auto mob : doomed)
    {
        if (auto r = edit::deleteObject(tx, mob); !r)
        {
            return r;
        }
        ++report.mobs;
    }
    return {};
}

constexpr Auid kAudioDissolve = "0c3bea41-fc05-11d2-8a29-0050040ef7d2"_auid;
constexpr Auid kParameterLevel = "e4962320-2267-11d3-8a4c-0050040ef7d2"_auid;
constexpr Auid kLinearInterpolation = "5b6c85a4-0ede-11d3-80a9-006008143e6f"_auid;
constexpr Auid kTypeRational = "03010100-0000-0000-060e-2b3401040101"_auid;

auto findIdentified(const Access& a, std::string_view cls, std::string_view idClass, const Auid& id) -> std::optional<ObjectId>
{
    const ClassFilter filter(a.doc_, cls);
    for (ObjectId i = 0; i < a.doc_.objectCount(); ++i)
    {
        if (filter(i) && a.doc_.isAttached(i))
        {
            const auto v = a.value(i, idClass, "Identification");
            if (v && v->is<Auid>() && v->as<Auid>() == id)
            {
                return i;
            }
        }
    }
    return std::nullopt;
}

/// Returns the dictionary definition of class `cls` identified by `id`, creating it in the dictionary's `setName`
/// with `name` and the properties `fill` sets if the file has none.
template <typename Fill>
auto ensureDefinition(edit::Transaction& tx, std::string_view cls, std::string_view setName, const Auid& id, const std::string& name, Fill fill) -> Result<ObjectId>
{
    const Access a(tx.document());
    if (const auto found = findIdentified(a, cls, "DefinitionObject", id))
    {
        return *found;
    }
    const auto header = tx.document().header();
    const auto dictionary = header == kNoObject ? std::nullopt : a.child(header, "Header", "Dictionary");
    const auto* classDef = a.model_.findClassByName(cls);
    if (!dictionary || classDef == nullptr)
    {
        return fail(Errc::not_found, "the file has no dictionary");
    }
    auto object = edit::createObject(tx, classDef->id);
    if (!object)
    {
        return object;
    }
    auto pid = [&](std::string_view c, std::string_view p) -> std::uint16_t { return pidOf(a, c, p).value_or(0); };
    for (const auto& r : { edit::setProperty(tx, *object, pid("DefinitionObject", "Identification"), Value(id)),
             edit::setProperty(tx, *object, pid("DefinitionObject", "Name"), Value(name)),
             edit::setProperty(tx, *object, pid("DefinitionObject", "Description"), Value(std::string{})),
             fill(*object),
             edit::insertIntoCollection(tx, *dictionary, pid("Dictionary", setName), 0, *object) })
    {
        if (!r)
        {
            return propagate(r);
        }
    }
    return object;
}

struct DissolveDefinitions
{
    ObjectId operation = kNoObject;
    ObjectId interpolation = kNoObject;
};

/// The Audio Dissolve operation, Level parameter and linear interpolation definitions Media Composer uses for audio
/// crossfades, added to the dictionary if missing. `sound` is the data definition the operation produces.
auto ensureDissolveDefinitions(edit::Transaction& tx, ObjectId sound) -> Result<DissolveDefinitions>
{
    const Access a(tx.document());
    auto pid = [&](std::string_view c, std::string_view p) -> std::uint16_t { return pidOf(a, c, p).value_or(0); };
    auto level = ensureDefinition(tx, "ParameterDefinition", "ParameterDefinitions", kParameterLevel, "Level", [&](ObjectId p) -> Result<void> {
        const auto meta = tx.document().metaDictionary();
        const auto rational = meta == kNoObject ? std::nullopt : findIdentified(a, "TypeDefinition", "MetaDefinition", kTypeRational);
        if (!rational)
        {
            return fail(Errc::not_found, "the file's metadictionary has no Rational type");
        }
        return edit::setWeakRef(tx, p, pid("ParameterDefinition", "Type"), *rational);
    });
    if (!level)
    {
        return propagate(level);
    }
    auto interpolation = ensureDefinition(tx, "InterpolationDefinition", "InterpolationDefinitions", kLinearInterpolation, "LinearInterp", [](ObjectId) -> Result<void> { return {}; });
    if (!interpolation)
    {
        return propagate(interpolation);
    }
    auto operation = ensureDefinition(tx, "OperationDefinition", "OperationDefinitions", kAudioDissolve, "Audio Dissolve", [&](ObjectId o) -> Result<void> {
        for (const auto& r : { edit::setWeakRef(tx, o, pid("OperationDefinition", "DataDefinition"), sound),
                 edit::setProperty(tx, o, pid("OperationDefinition", "IsTimeWarp"), Value(false)),
                 edit::setProperty(tx, o, pid("OperationDefinition", "NumberInputs"), Value(std::int64_t{ 2 })),
                 edit::setProperty(tx, o, pid("OperationDefinition", "Bypass"), Value(std::uint64_t{ 1 })) })
        {
            if (!r)
            {
                return r;
            }
        }
        return {};
    });
    if (!operation)
    {
        return propagate(operation);
    }
    return DissolveDefinitions{ *operation, *interpolation };
}

/// An Audio Dissolve transition of `length` as Media Composer writes one: a linear Level ramp from 0 to 1.
auto makeDissolve(edit::Transaction& tx, const TrackRef& track, const DissolveDefinitions& defs, std::int64_t length, std::int64_t cutPoint) -> Result<ObjectId>
{
    const Access a(tx.document());
    auto pid = [&](std::string_view c, std::string_view p) -> std::uint16_t { return pidOf(a, c, p).value_or(0); };
    auto create = [&](std::string_view cls) -> Result<ObjectId> { return edit::createObject(tx, a.model_.findClassByName(cls)->id); };
    auto transition = create("Transition");
    auto group = create("OperationGroup");
    auto varying = create("VaryingValue");
    auto start = create("ControlPoint");
    auto end = create("ControlPoint");
    for (const auto* r : { &transition, &group, &varying, &start, &end })
    {
        if (!*r)
        {
            return *r;
        }
    }
    const auto point = [&](ObjectId p, std::int64_t at) -> std::array<Result<void>, 2> {
        return { edit::setProperty(tx, p, pid("ControlPoint", "Time"), rateValue({ at, 1 })),
            edit::setProperty(tx, p, pid("ControlPoint", "Value"), Value(Value::Indirect{ kTypeRational, { rateValue({ at, 1 }) } })) };
    };
    std::vector<Result<void>> steps;
    std::ranges::move(point(*start, 0), std::back_inserter(steps));
    std::ranges::move(point(*end, 1), std::back_inserter(steps));
    steps.push_back(edit::setProperty(tx, *varying, pid("Parameter", "Definition"), Value(kParameterLevel)));
    steps.push_back(edit::setWeakRef(tx, *varying, pid("VaryingValue", "Interpolation"), defs.interpolation));
    steps.push_back(edit::insertIntoCollection(tx, *varying, pid("VaryingValue", "PointList"), 0, *start));
    steps.push_back(edit::insertIntoCollection(tx, *varying, pid("VaryingValue", "PointList"), 1, *end));
    steps.push_back(copyDataDefinition(tx, track.sequence, *group));
    steps.push_back(setLength(tx, *group, length));
    steps.push_back(edit::setWeakRef(tx, *group, pid("OperationGroup", "Operation"), defs.operation));
    steps.push_back(edit::insertIntoCollection(tx, *group, pid("OperationGroup", "Parameters"), 0, *varying));
    steps.push_back(copyDataDefinition(tx, track.sequence, *transition));
    steps.push_back(setLength(tx, *transition, length));
    steps.push_back(setInt(tx, *transition, "Transition", "CutPoint", cutPoint));
    steps.push_back(edit::setStrongRef(tx, *transition, pid("Transition", "OperationGroup"), *group));
    for (const auto& r : steps)
    {
        if (!r)
        {
            return propagate(r);
        }
    }
    return transition;
}

/// Media available after the end of a clip (`after`) or before its start, across all its channels; 0 if its length
/// cannot change, and `cap` if its source's length is unknown.
auto handle(const Access& a, const Entry& e, bool after, std::int64_t cap) -> std::int64_t
{
    if (!e.clip || !e.locked.empty())
    {
        return 0;
    }
    std::int64_t available = cap;
    for (const auto clip : sourceClipsOf(a, e.id))
    {
        if (!a.isA(clip, "SourceClip"))
        {
            return 0;
        }
        const auto start = a.integer(clip, "SourceClip", "StartTime").value_or(0);
        if (!after)
        {
            available = std::min(available, start);
        }
        else if (const auto length = sourceLength(a, clip))
        {
            available = std::min(available, *length - start - lengthOf(a, clip));
        }
    }
    return std::max<std::int64_t>(available, 0);
}

/// Where and how long, for messages: "Audio 2 at 12.500 s" and "3 frames".
struct FadeLocator
{
    std::string track;
    Rational rate;

    [[nodiscard]] auto at(std::int64_t position) const -> std::string
    {
        return std::format("{} at {:.3f} s", track, rate.isZero() ? 0.0 : static_cast<double>(position) / rate.toDouble());
    }

    [[nodiscard]] auto units(std::int64_t n) const -> std::string
    {
        const bool frames = rate.isZero() || rate.toDouble() <= 200.0;
        return std::format("{} {}{}", n, frames ? "frame" : "sample", n == 1 ? "" : "s");
    }
};

auto locatorFor(const Access& a, const TrackRef& track) -> FadeLocator
{
    const auto slotName = a.string(track.slot, "MobSlot", "SlotName");
    return { slotName.empty() ? std::format("Track {}", a.integer(track.slot, "MobSlot", "SlotID").value_or(0)) : slotName,
        a.rational(track.slot, "TimelineMobSlot", "EditRate").value_or(Rational{}) };
}

/// The slots of every attached composition that already hold a sequence (see `existingSequence`).
auto compositionSequenceSlots(const Access& a) -> std::vector<ObjectId>
{
    const ClassFilter isComposition(a.doc_, "CompositionMob");
    std::vector<ObjectId> slots;
    for (ObjectId i = 0; i < a.doc_.objectCount(); ++i)
    {
        if (isComposition(i) && a.doc_.isAttached(i))
        {
            std::ranges::copy_if(a.children(i, "Mob", "Slots"), std::back_inserter(slots), [&](ObjectId slot) -> bool { return existingSequence(a, slot).has_value(); });
        }
    }
    return slots;
}

auto replaceFadeAt(edit::Transaction& tx, const TrackRef& track, std::size_t index, std::span<const ObjectId> replacement) -> Result<void>
{
    if (auto removed = removeAt(tx, track, index); !removed)
    {
        return propagate(removed);
    }
    for (std::size_t n = 0; n < replacement.size(); ++n)
    {
        if (auto r = insertAt(tx, track, index + n, replacement[n]); !r)
        {
            return r;
        }
    }
    return {};
}

/// Converts the rendered fade at `index` (role `role`) to a dissolve as long as the clips' media allows (see
/// `convertRenderedFades`).
auto convertFade(edit::Transaction& tx, const TrackRef& track, std::size_t index, Rendered role, const FadeLocator& where, std::optional<DissolveDefinitions>& defs, FadeConversionReport& report) -> Result<void>
{
    const Access a(tx.document());
    const auto list = entries(a, track.sequence);
    const auto& fade = list[index];
    const auto length = fade.length;
    const auto extendBefore = role == Rendered::fadeIn ? 0 : std::min(handle(a, list[index - 1], true, length), length);
    const auto extendAfter = role == Rendered::fadeOut ? 0 : std::min(handle(a, list[index + 1], false, length), length);
    const auto dissolve = role == Rendered::crossfade ? extendBefore + extendAfter - length : extendBefore + extendAfter;
    const auto name = describe(role);
    if (dissolve < 0 || (dissolve == 0 && role != Rendered::crossfade))
    {
        ++report.kept;
        report.notes.push_back(std::format("{}: {} left rendered (no media handle)", where.at(fade.start), name));
        return {};
    }
    if (!defs)
    {
        const auto sound = a.weak(track.sequence, "Component", "DataDefinition");
        if (!sound)
        {
            return fail(Errc::invalid_argument, "the track has no data definition");
        }
        auto made = ensureDissolveDefinitions(tx, *sound);
        if (!made)
        {
            return propagate(made);
        }
        defs = *made;
    }
    if (extendBefore > 0)
    {
        if (auto r = setSegmentLength(tx, list[index - 1].id, list[index - 1].length + extendBefore); !r)
        {
            return r;
        }
    }
    if (extendAfter > 0)
    {
        if (auto r = setSegmentLength(tx, list[index + 1].id, list[index + 1].length + extendAfter); !r)
        {
            return r;
        }
        if (auto r = adjustStart(tx, list[index + 1].id, -extendAfter); !r)
        {
            return r;
        }
    }
    std::vector<ObjectId> replacement;
    if (dissolve > 0)
    {
        std::int64_t cutPoint = dissolve / 2;
        if (role != Rendered::crossfade)
        {
            cutPoint = role == Rendered::fadeOut ? dissolve : 0;
        }
        auto transition = makeDissolve(tx, track, *defs, dissolve, cutPoint);
        if (!transition)
        {
            return propagate(transition);
        }
        replacement.push_back(*transition);
    }
    if (role != Rendered::crossfade)
    {
        auto silence = makeFiller(tx, track, length);
        if (!silence)
        {
            return propagate(silence);
        }
        replacement.insert(role == Rendered::fadeIn ? replacement.begin() : replacement.end(), *silence);
    }
    if (auto r = replaceFadeAt(tx, track, index, replacement); !r)
    {
        return r;
    }
    if (dissolve == 0)
    {
        ++report.cuts;
        report.notes.push_back(std::format("{}: {} replaced with a cut (too little media handle)", where.at(fade.start), name));
    }
    else if (dissolve < length)
    {
        ++report.shortened;
        report.notes.push_back(std::format("{}: {} shortened from {} to {} (too little media handle)", where.at(fade.start), name, where.units(length), where.units(dissolve)));
    }
    else
    {
        ++report.converted;
    }
    return {};
}

auto convertRenderedFadesIn(edit::Transaction& tx, const TrackRef& track, std::optional<DissolveDefinitions>& defs, FadeConversionReport& report) -> Result<void>
{
    const Access a(tx.document());
    const auto initial = entries(a, track.sequence);
    const auto roles = renderedRoles(tx.document(), initial);
    const auto where = locatorFor(a, track);
    bool changed = false;
    for (std::size_t i = initial.size(); i-- > 0;)
    {
        const auto role = roles[i];
        if (role != Rendered::crossfade && role != Rendered::fadeIn && role != Rendered::fadeOut)
        {
            continue;
        }
        if (auto r = convertFade(tx, track, i, role, where, defs, report); !r)
        {
            return r;
        }
        changed = true;
    }
    return changed ? normalize(tx, track) : Result<void>{};
}

/// Removes the rendered fade, crossfade or fade region at `index` (role `role`), as `removeRenderedFades` describes.
auto removeFadeAt(edit::Transaction& tx, const TrackRef& track, std::size_t index, Rendered role, const FadeLocator& where, FadeRemovalReport& report) -> Result<void>
{
    const Access a(tx.document());
    const auto list = entries(a, track.sequence);
    const auto length = list[index].length;
    std::int64_t before = 0;
    std::int64_t after = 0;
    if (role == Rendered::fadeOut)
    {
        before = std::min(handle(a, list[index - 1], true, length), length);
    }
    else if (role == Rendered::fadeIn)
    {
        after = std::min(handle(a, list[index + 1], false, length), length);
    }
    else if (role == Rendered::crossfade)
    {
        const auto hA = handle(a, list[index - 1], true, length);
        const auto hB = handle(a, list[index + 1], false, length);
        after = std::min(hB, length / 2);
        before = std::min(hA, length - after);
        after = std::min(hB, length - before);
    }
    const auto gap = length - before - after;
    if (before > 0)
    {
        if (auto r = setSegmentLength(tx, list[index - 1].id, list[index - 1].length + before); !r)
        {
            return r;
        }
    }
    if (after > 0)
    {
        if (auto r = setSegmentLength(tx, list[index + 1].id, list[index + 1].length + after); !r)
        {
            return r;
        }
        if (auto r = adjustStart(tx, list[index + 1].id, -after); !r)
        {
            return r;
        }
    }
    std::vector<ObjectId> replacement;
    if (gap > 0)
    {
        auto silence = makeFiller(tx, track, gap);
        if (!silence)
        {
            return propagate(silence);
        }
        replacement.push_back(*silence);
    }
    if (auto r = replaceFadeAt(tx, track, index, replacement); !r)
    {
        return r;
    }
    if (role == Rendered::region)
    {
        ++report.silenced;
    }
    else if (gap == 0)
    {
        ++report.cuts;
    }
    else
    {
        ++report.silenced;
        report.notes.push_back(std::format("{}: {} replaced with {} of silence (too little media handle)", where.at(list[index].start), describe(role), where.units(gap)));
    }
    return {};
}

auto removeRenderedFadesIn(edit::Transaction& tx, const TrackRef& track, FadeRemovalReport& report) -> Result<void>
{
    const Access a(tx.document());
    const Projector projector(tx.document());
    const auto initial = entries(a, track.sequence);
    const auto roles = renderedRoles(tx.document(), initial);
    const auto where = locatorFor(a, track);
    bool changed = false;
    for (std::size_t i = initial.size(); i-- > 0;)
    {
        const auto role = roles[i];
        const bool fade = role == Rendered::crossfade || role == Rendered::fadeIn || role == Rendered::fadeOut;
        const bool fadeRegion = role == Rendered::region && renderedNameOf(a, projector, initial[i].id) == RenderedName::fade;
        if (!fade && !fadeRegion)
        {
            continue;
        }
        if (auto r = removeFadeAt(tx, track, i, role, where, report); !r)
        {
            return r;
        }
        changed = true;
    }
    return changed ? normalize(tx, track) : Result<void>{};
}

}

auto removeSampleAccurateEdits(edit::Transaction& tx) -> Result<SampleAccurateEditReport>
{
    SampleAccurateEditReport report;
    const Access a(tx.document());
    const Projector projector(tx.document());
    const ClassFilter isComposition(tx.document(), "CompositionMob");
    std::vector<ObjectId> slots;
    for (ObjectId i = 0; i < tx.document().objectCount(); ++i)
    {
        if (isComposition(i) && tx.document().isAttached(i))
        {
            std::ranges::copy(a.children(i, "Mob", "Slots"), std::back_inserter(slots));
        }
    }
    for (const auto slot : slots)
    {
        if (!existingSequence(a, slot))
        {
            continue;
        }
        auto track = openTrack(tx, slot);
        if (!track)
        {
            return propagate(track);
        }
        if (auto r = removeSampleAccurateEditsFrom(tx, *track, projector, report); !r)
        {
            return propagate(r);
        }
    }
    DeletionCounts deleted;
    if (auto r = deleteUnusedRenderedMobs(tx, RenderedName::seam, deleted); !r)
    {
        return propagate(r);
    }
    report.mobsDeleted = deleted.mobs;
    report.essenceDeleted = deleted.essence;
    return report;
}

auto lift(edit::Transaction& tx, ObjectId item, std::vector<std::string>* warnings) -> Result<void>
{
    auto found = locate(tx, item);
    if (!found)
    {
        return propagate(found);
    }
    auto& [track, index] = *found;
    const Access a(tx.document());
    if (a.isA(item, "Transition"))
    {
        if (auto r = cutTransition(tx, track, index); !r)
        {
            return r;
        }
        return normalize(tx, track);
    }
    if (const auto role = renderedRoles(tx.document(), entries(a, track.sequence)).at(index); role != Rendered::none)
    {
        if (auto r = renderedToCut(tx, track, index, warnings); !r)
        {
            return r;
        }
        return normalize(tx, track);
    }
    auto absorbed = absorbRendered(tx, track, index, true, true, warnings);
    if (!absorbed)
    {
        return propagate(absorbed);
    }
    index = *absorbed;
    auto filler = makeFiller(tx, track, lengthOf(a, item));
    if (!filler)
    {
        return propagate(filler);
    }
    if (auto r = removeAt(tx, track, index); !r)
    {
        return propagate(r);
    }
    if (auto r = insertAt(tx, track, index, *filler); !r)
    {
        return r;
    }
    return normalize(tx, track);
}

auto rippleDelete(edit::Transaction& tx, ObjectId item, std::vector<std::string>* warnings) -> Result<void>
{
    auto found = locate(tx, item);
    if (!found)
    {
        return propagate(found);
    }
    auto [track, index] = *found;
    const Access a(tx.document());
    if (a.isA(item, "Transition"))
    {
        if (auto r = cutTransition(tx, track, index); !r)
        {
            return r;
        }
        return normalize(tx, track);
    }
    if (renderedRoles(tx.document(), entries(a, track.sequence)).at(index) != Rendered::none)
    {
        return fail(Errc::unsupported, "rendered fades are removed with lift, which replaces them with a cut");
    }
    auto absorbed = absorbRendered(tx, track, index, true, true, warnings);
    if (!absorbed)
    {
        return propagate(absorbed);
    }
    index = *absorbed;
    auto list = entries(a, track.sequence);
    if (index + 1 < list.size() && list[index + 1].transition)
    {
        if (auto r = cutTransition(tx, track, index + 1); !r)
        {
            return r;
        }
    }
    if (index > 0 && list[index - 1].transition)
    {
        if (auto r = cutTransition(tx, track, index - 1); !r)
        {
            return r;
        }
        --index;
    }
    if (auto r = removeAt(tx, track, index); !r)
    {
        return propagate(r);
    }
    return normalize(tx, track);
}

auto trim(edit::Transaction& tx, ObjectId item, Edge edge, std::int64_t delta, bool ripple, std::vector<std::string>* warnings) -> Result<void>
{
    auto found = locate(tx, item);
    if (!found)
    {
        return propagate(found);
    }
    auto& [track, index] = *found;
    const Access a(tx.document());
    {
        const auto before = entries(a, track.sequence);
        const auto edgeBefore = edge == Edge::head ? before[index].start : before[index].start + before[index].length;
        auto absorbed = absorbRendered(tx, track, index, edge == Edge::head, edge == Edge::tail, warnings);
        if (!absorbed)
        {
            return propagate(absorbed);
        }
        index = *absorbed;
        const auto after = entries(a, track.sequence);
        const auto edgeAfter = edge == Edge::head ? after[index].start : after[index].start + after[index].length;
        delta -= edgeAfter - edgeBefore;
    }
    const auto list = entries(a, track.sequence);
    const auto& self = list[index];
    if (self.transition)
    {
        return fail(Errc::unsupported, "transitions are trimmed by editing their length");
    }
    if (delta == 0)
    {
        return {};
    }
    const bool head = edge == Edge::head;
    constexpr auto kNone = std::numeric_limits<std::size_t>::max();
    std::size_t neighbourIndex = kNone;
    if (head && index > 0)
    {
        neighbourIndex = index - 1;
    }
    else if (!head && index + 1 < list.size())
    {
        neighbourIndex = index + 1;
    }
    if (neighbourIndex != kNone && list[neighbourIndex].transition)
    {
        return fail(Errc::unsupported, "remove the transition at this edit point first");
    }
    const auto length = head ? self.length - delta : self.length + delta;
    if (length < 1)
    {
        return fail(Errc::invalid_argument, "the segment would become empty");
    }
    if (auto r = setSegmentLength(tx, item, length); !r)
    {
        return r;
    }
    if (head && self.clip)
    {
        if (auto r = adjustStart(tx, item, delta); !r)
        {
            return r;
        }
    }
    if (!ripple && neighbourIndex != kNone)
    {
        const auto& other = list[neighbourIndex];
        const auto otherLength = head ? other.length + delta : other.length - delta;
        if (otherLength < (other.filler ? 0 : 1))
        {
            return fail(Errc::invalid_argument, "the neighbouring segment would become empty");
        }
        if (auto r = setSegmentLength(tx, other.id, otherLength); !r)
        {
            return r;
        }
        if (!head && other.clip)
        {
            if (auto r = adjustStart(tx, other.id, delta); !r)
            {
                return r;
            }
        }
        if (auto r = checkWithinSource(a, other.id); !r)
        {
            return r;
        }
    }
    if (auto r = checkWithinSource(a, item); !r)
    {
        return r;
    }
    return normalize(tx, track);
}

auto place(edit::Transaction& tx, ObjectId slot, std::int64_t position, ObjectId segment, bool insert) -> Result<void>
{
    auto track = openTrack(tx, slot);
    if (!track)
    {
        return propagate(track);
    }
    const Access a(tx.document());
    if (segment >= tx.document().objectCount() || tx.document().object(segment).parent != kNoObject || !a.isA(segment, "Segment"))
    {
        return fail(Errc::invalid_argument, "only a detached segment can be placed");
    }
    if (!sameDataDefinition(a, segment, track->sequence))
    {
        return fail(Errc::invalid_argument, "the segment's data kind does not match the track");
    }
    const auto length = lengthOf(a, segment);
    if (length < 1)
    {
        return fail(Errc::invalid_argument, "the segment has no length");
    }
    if (!insert)
    {
        for (const auto& e : entries(a, track->sequence))
        {
            if (e.transition && e.start < position + length && e.start + e.length > position)
            {
                return fail(Errc::invalid_argument, "the range overlaps a transition");
            }
        }
    }
    auto first = cutAt(tx, *track, position);
    if (!first)
    {
        return propagate(first);
    }
    if (!insert)
    {
        auto last = cutAt(tx, *track, position + length);
        if (!last)
        {
            return propagate(last);
        }
        const auto end = std::min(*last, components(a, track->sequence).size());
        for (auto i = end; i > *first; --i)
        {
            auto removed = removeAt(tx, *track, i - 1);
            if (!removed)
            {
                return propagate(removed);
            }
            if (auto r = edit::deleteObject(tx, *removed, true); !r && tx.document().object(*removed).parent != kNoObject)
            {
                return r;
            }
        }
    }
    {
        const auto list = entries(a, track->sequence);
        const auto roles = renderedRoles(tx.document(), list);
        const bool before = *first > 0 && roles[*first - 1] != Rendered::none;
        const bool after = *first < list.size() && roles[*first] != Rendered::none;
        if (before || after)
        {
            const auto role = before ? roles[*first - 1] : roles[*first];
            return fail(Errc::unsupported, std::format("the clip would sit next to a rendered {} that belongs to other clips; lift the {} first to replace it with a cut", describe(role), describe(role)));
        }
    }
    if (auto r = insertAt(tx, *track, *first, segment); !r)
    {
        return r;
    }
    return normalize(tx, *track);
}

auto placeClip(edit::Transaction& tx, ObjectId slot, std::int64_t position, ObjectId sourceMob, std::uint32_t sourceSlot, std::int64_t sourceIn, std::int64_t length, bool insert) -> Result<ObjectId>
{
    auto track = openTrack(tx, slot);
    if (!track)
    {
        return propagate(track);
    }
    const Access a(tx.document());
    if (sourceMob >= tx.document().objectCount() || !a.isA(sourceMob, "Mob"))
    {
        return fail(Errc::invalid_argument, "the source is not a mob");
    }
    const auto slots = a.children(sourceMob, "Mob", "Slots");
    if (std::ranges::none_of(slots, [&](ObjectId s) -> bool { return a.integer(s, "MobSlot", "SlotID") == static_cast<std::int64_t>(sourceSlot); }))
    {
        return fail(Errc::invalid_argument, std::format("the source mob has no slot {}", sourceSlot));
    }
    const auto mobId = a.value(sourceMob, "Mob", "MobID");
    if (!mobId)
    {
        return fail(Errc::invalid_argument, "the source mob has no MobID");
    }
    auto clip = edit::createObject(tx, a.model_.findClassByName("SourceClip")->id);
    if (!clip)
    {
        return clip;
    }
    auto sourceIdPid = pidOf(a, "SourceReference", "SourceID");
    if (!sourceIdPid)
    {
        return propagate(sourceIdPid);
    }
    for (const auto& r : {
             copyDataDefinition(tx, track->sequence, *clip),
             setLength(tx, *clip, length),
             edit::setProperty(tx, *clip, *sourceIdPid, *mobId),
             setInt(tx, *clip, "SourceReference", "SourceMobSlotID", sourceSlot),
             setInt(tx, *clip, "SourceClip", "StartTime", sourceIn),
         })
    {
        if (!r)
        {
            return propagate(r);
        }
    }
    if (auto r = checkWithinSource(a, *clip); !r)
    {
        return propagate(r);
    }
    if (auto r = place(tx, slot, position, *clip, insert); !r)
    {
        return propagate(r);
    }
    return clip;
}

auto move(edit::Transaction& tx, ObjectId item, ObjectId toSlot, std::int64_t position, bool ripple, std::vector<std::string>* warnings) -> Result<void>
{
    auto found = locate(tx, item);
    if (!found)
    {
        return propagate(found);
    }
    auto [track, index] = *found;
    const Access a(tx.document());
    if (a.isA(item, "Transition"))
    {
        return fail(Errc::unsupported, "transitions cannot be moved");
    }
    auto absorbed = absorbRendered(tx, track, index, true, true, warnings);
    if (!absorbed)
    {
        return propagate(absorbed);
    }
    index = *absorbed;
    if (ripple)
    {
        const auto list = entries(a, track.sequence);
        if (index + 1 < list.size() && list[index + 1].transition)
        {
            if (auto r = cutTransition(tx, track, index + 1); !r)
            {
                return r;
            }
        }
        if (index > 0 && list[index - 1].transition)
        {
            if (auto r = cutTransition(tx, track, index - 1); !r)
            {
                return r;
            }
            --index;
        }
        if (auto r = removeAt(tx, track, index); !r)
        {
            return propagate(r);
        }
    }
    else
    {
        auto filler = makeFiller(tx, track, lengthOf(a, item));
        if (!filler)
        {
            return propagate(filler);
        }
        if (auto r = removeAt(tx, track, index); !r)
        {
            return propagate(r);
        }
        if (auto r = insertAt(tx, track, index, *filler); !r)
        {
            return r;
        }
    }
    if (auto r = normalize(tx, track); !r)
    {
        return r;
    }
    return place(tx, toSlot, position, item, false);
}

auto addTrack(edit::Transaction& tx, ObjectId mob, TrackKind kind, const std::string& name) -> Result<ObjectId>
{
    const Access a(tx.document());
    if (mob >= tx.document().objectCount() || !a.isA(mob, "Mob"))
    {
        return fail(Errc::invalid_argument, "tracks can only be added to a mob");
    }
    if (kind != TrackKind::picture && kind != TrackKind::sound)
    {
        return fail(Errc::unsupported, "only picture and sound tracks can be added");
    }
    const Projector projector(tx.document());
    std::optional<ObjectId> definition;
    for (const auto s : a.children(mob, "Mob", "Slots"))
    {
        const auto segment = a.child(s, "MobSlot", "Segment");
        if (segment && projector.trackKindOf(*segment) == kind)
        {
            definition = a.weak(*segment, "Component", "DataDefinition");
            if (definition)
            {
                break;
            }
        }
    }
    if (!definition && kind == TrackKind::picture)
    {
        definition = findDataDefinition(a, { "01030202-0100-0000-060e-2b3404010101"_auid, "6f3c8ce1-6cef-11d2-807d-006008143e6f"_auid }, "Picture");
    }
    else if (!definition)
    {
        definition = findDataDefinition(a, { "01030202-0200-0000-060e-2b3404010101"_auid, "78e1ebe1-6cef-11d2-807d-006008143e6f"_auid }, "Sound");
    }
    if (!definition)
    {
        return fail(Errc::not_found, "the file has no suitable data definition");
    }
    std::uint32_t physical = 1;
    for (const auto s : a.children(mob, "Mob", "Slots"))
    {
        const auto segment = a.child(s, "MobSlot", "Segment");
        physical += segment && a.isA(s, "TimelineMobSlot") && projector.trackKindOf(*segment) == kind ? 1U : 0U;
    }
    const auto rate = firstTimelineRate(a, mob);
    const auto slotId = nextSlotId(a, mob);
    auto slot = edit::createObject(tx, a.model_.findClassByName("TimelineMobSlot")->id);
    auto sequence = edit::createObject(tx, a.model_.findClassByName("Sequence")->id);
    if (!slot || !sequence)
    {
        return fail(Errc::not_found, "the model lacks TimelineMobSlot or Sequence");
    }
    auto pid = [&](std::string_view cls, std::string_view prop) -> unsigned short { return pidOf(a, cls, prop).value_or(0); };
    std::vector<Result<void>> steps;
    steps.push_back(edit::setProperty(tx, *slot, pid("MobSlot", "SlotID"), Value(std::uint64_t{ slotId })));
    steps.push_back(edit::setProperty(tx, *slot, pid("TimelineMobSlot", "EditRate"), rateValue(rate)));
    steps.push_back(edit::setProperty(tx, *slot, pid("TimelineMobSlot", "Origin"), Value(std::int64_t{ 0 })));
    steps.push_back(edit::setProperty(tx, *slot, pid("MobSlot", "PhysicalTrackNumber"), Value(std::uint64_t{ physical })));
    if (!name.empty())
    {
        steps.push_back(edit::setProperty(tx, *slot, pid("MobSlot", "SlotName"), Value(name)));
    }
    steps.push_back(edit::setWeakRef(tx, *sequence, pid("Component", "DataDefinition"), *definition));
    steps.push_back(edit::ensureCollection(tx, *sequence, pid("Sequence", "Components")));
    steps.push_back(setLength(tx, *sequence, 0));
    steps.push_back(edit::setStrongRef(tx, *slot, pid("MobSlot", "Segment"), *sequence));
    steps.push_back(edit::insertIntoCollection(tx, mob, pid("Mob", "Slots"), a.children(mob, "Mob", "Slots").size(), *slot));
    for (const auto& r : steps)
    {
        if (!r)
        {
            return propagate(r);
        }
    }
    return slot;
}

auto removeTrack(edit::Transaction& tx, ObjectId slot) -> Result<void>
{
    const Access a(tx.document());
    if (slot >= tx.document().objectCount() || !a.isA(slot, "MobSlot"))
    {
        return fail(Errc::invalid_argument, "the object is not a track");
    }
    return edit::deleteObject(tx, slot);
}

auto addMarker(edit::Transaction& tx, ObjectId mob, std::int64_t position, const std::string& comment) -> Result<ObjectId>
{
    const Access a(tx.document());
    if (mob >= tx.document().objectCount() || !a.isA(mob, "Mob"))
    {
        return fail(Errc::invalid_argument, "markers can only be added to a mob");
    }
    auto pid = [&](std::string_view cls, std::string_view prop) -> unsigned short { return pidOf(a, cls, prop).value_or(0); };
    std::optional<ObjectId> sequence;
    for (const auto s : a.children(mob, "Mob", "Slots"))
    {
        const auto segment = a.child(s, "MobSlot", "Segment");
        if (a.isA(s, "EventMobSlot") && segment && a.isA(*segment, "Sequence"))
        {
            sequence = segment;
            break;
        }
    }
    if (!sequence)
    {
        const auto definition = findDataDefinition(a, { "01030201-1000-0000-060e-2b3404010101"_auid }, "Descriptive");
        std::uint64_t eventSlots = 0;
        for (const auto s : a.children(mob, "Mob", "Slots"))
        {
            eventSlots += a.isA(s, "EventMobSlot") ? 1U : 0U;
        }
        if (!definition)
        {
            return fail(Errc::not_found, "the file has no descriptive metadata data definition");
        }
        auto slot = edit::createObject(tx, a.model_.findClassByName("EventMobSlot")->id);
        auto created = edit::createObject(tx, a.model_.findClassByName("Sequence")->id);
        if (!slot || !created)
        {
            return fail(Errc::not_found, "the model lacks EventMobSlot or Sequence");
        }
        for (const auto& r : {
                 edit::setProperty(tx, *slot, pid("MobSlot", "SlotID"), Value(std::uint64_t{ nextSlotId(a, mob) })),
                 edit::setProperty(tx, *slot, pid("EventMobSlot", "EditRate"), rateValue(firstTimelineRate(a, mob))),
                 edit::setProperty(tx, *slot, pid("MobSlot", "PhysicalTrackNumber"), Value(std::uint64_t{ eventSlots + 1 })),
                 edit::setWeakRef(tx, *created, pid("Component", "DataDefinition"), *definition),
                 edit::ensureCollection(tx, *created, pid("Sequence", "Components")),
                 edit::setStrongRef(tx, *slot, pid("MobSlot", "Segment"), *created),
                 edit::insertIntoCollection(tx, mob, pid("Mob", "Slots"), a.children(mob, "Mob", "Slots").size(), *slot),
             })
        {
            if (!r)
            {
                return propagate(r);
            }
        }
        sequence = *created;
    }
    auto marker = edit::createObject(tx, a.model_.findClassByName("DescriptiveMarker")->id);
    if (!marker)
    {
        return marker;
    }
    std::optional<std::int64_t> described;
    const Projector projector(tx.document());
    for (const auto s : a.children(mob, "Mob", "Slots"))
    {
        const auto segment = a.child(s, "MobSlot", "Segment");
        if (a.isA(s, "TimelineMobSlot") && segment && (!described || projector.trackKindOf(*segment) == TrackKind::picture))
        {
            const bool picture = projector.trackKindOf(*segment) == TrackKind::picture;
            if (!described || picture)
            {
                described = a.integer(s, "MobSlot", "SlotID");
            }
            if (picture)
            {
                break;
            }
        }
    }
    Value::Array slots;
    if (described)
    {
        slots.emplace_back(static_cast<std::uint64_t>(*described));
    }
    for (const auto& r : {
             copyDataDefinition(tx, *sequence, *marker),
             edit::setProperty(tx, *marker, pid("Event", "Position"), Value(position)),
             edit::setProperty(tx, *marker, pid("Event", "Comment"), Value(comment)),
             edit::setProperty(tx, *marker, pid("DescriptiveMarker", "DescribedSlots"), Value(std::move(slots))),
         })
    {
        if (!r)
        {
            return propagate(r);
        }
    }
    const auto existing = components(a, *sequence);
    std::size_t index = 0;
    while (index < existing.size() && a.integer(existing[index], "Event", "Position").value_or(0) <= position)
    {
        ++index;
    }
    if (auto r = edit::insertIntoCollection(tx, *sequence, pid("Sequence", "Components"), index, *marker); !r)
    {
        return propagate(r);
    }
    return marker;
}

auto rewriteLocators(edit::Transaction& tx, const std::function<std::optional<std::string>(const std::string& url)>& rewrite) -> Result<std::size_t>
{
    const Access a(tx.document());
    auto pid = pidOf(a, "NetworkLocator", "URLString");
    if (!pid)
    {
        return propagate(pid);
    }
    std::size_t changed = 0;
    for (std::size_t i = 0; i < tx.document().objectCount(); ++i)
    {
        if (!a.isA(i, "NetworkLocator") || !tx.document().isAttached(i))
        {
            continue;
        }
        const auto original = a.string(i, "NetworkLocator", "URLString");
        const auto url = rewrite(original);
        if (url && *url != original)
        {
            if (auto r = edit::setProperty(tx, i, *pid, Value(*url)); !r)
            {
                return propagate(r);
            }
            ++changed;
        }
    }
    return changed;
}

auto relink(edit::Transaction& tx, const std::string& find, const std::string& replace) -> Result<std::size_t>
{
    if (find.empty())
    {
        return fail(Errc::invalid_argument, "the text to find is empty");
    }
    return rewriteLocators(tx, [&](const std::string& original) -> std::optional<std::string> {
        auto url = original;
        for (auto pos = url.find(find); pos != std::string::npos; pos = url.find(find, pos + replace.size()))
        {
            url.replace(pos, find.size(), replace);
        }
        return url;
    });
}

auto convertRenderedFades(edit::Transaction& tx) -> Result<FadeConversionReport>
{
    FadeConversionReport report;
    if (!writtenByProTools(tx.document()))
    {
        return report;
    }
    const Access a(tx.document());
    std::optional<DissolveDefinitions> defs;
    for (const auto slot : compositionSequenceSlots(a))
    {
        auto track = openTrack(tx, slot);
        if (!track)
        {
            return propagate(track);
        }
        if (auto r = convertRenderedFadesIn(tx, *track, defs, report); !r)
        {
            return propagate(r);
        }
    }
    DeletionCounts deleted;
    if (auto r = deleteUnusedRenderedMobs(tx, RenderedName::fade, deleted); !r)
    {
        return propagate(r);
    }
    report.mobsDeleted = deleted.mobs;
    report.essenceDeleted = deleted.essence;
    return report;
}

auto removeRenderedFades(edit::Transaction& tx) -> Result<FadeRemovalReport>
{
    FadeRemovalReport report;
    if (!writtenByProTools(tx.document()))
    {
        return report;
    }
    const Access a(tx.document());
    for (const auto slot : compositionSequenceSlots(a))
    {
        auto track = openTrack(tx, slot);
        if (!track)
        {
            return propagate(track);
        }
        if (auto r = removeRenderedFadesIn(tx, *track, report); !r)
        {
            return propagate(r);
        }
    }
    DeletionCounts deleted;
    if (auto r = deleteUnusedRenderedMobs(tx, RenderedName::fade, deleted); !r)
    {
        return propagate(r);
    }
    report.mobsDeleted = deleted.mobs;
    report.essenceDeleted = deleted.essence;
    return report;
}

}
