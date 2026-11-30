#pragma once

#include <aaf/core/document.hpp>
#include <aaf/timeline/rational.hpp>
#include <aaf/timeline/timeline.hpp>

#include <span>

#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace aaf::timeline::detail
{

/// Convenience accessors for reading AAF properties by class and property name.
class Access
{
public:
    explicit Access(const Document& doc) :
        doc_(doc),
        model_(doc.model())
    {
    }

    [[nodiscard]] auto isA(ObjectId id, std::string_view className) const -> bool
    {
        const auto* cls = model_.findClassByName(className);
        return cls != nullptr && id < doc_.objectCount() && model_.isA(doc_.object(id).classId, cls->id);
    }

    [[nodiscard]] auto value(ObjectId id, std::string_view cls, std::string_view name) const -> std::optional<Value>
    {
        return doc_.value(id, cls, name);
    }

    [[nodiscard]] auto integer(ObjectId id, std::string_view cls, std::string_view name) const -> std::optional<std::int64_t>
    {
        const auto v = value(id, cls, name);
        if (!v)
        {
            return std::nullopt;
        }
        if (v->is<std::int64_t>())
        {
            return v->as<std::int64_t>();
        }
        if (v->is<std::uint64_t>() && v->as<std::uint64_t>() <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
        {
            return static_cast<std::int64_t>(v->as<std::uint64_t>());
        }
        return std::nullopt;
    }

    [[nodiscard]] auto string(ObjectId id, std::string_view cls, std::string_view name) const -> std::string
    {
        const auto v = value(id, cls, name);
        return v && v->is<std::string>() ? v->as<std::string>() : std::string{};
    }

    [[nodiscard]] auto rational(ObjectId id, std::string_view cls, std::string_view name) const -> std::optional<Rational>
    {
        const auto v = value(id, cls, name);
        if (!v || !v->is<Value::Record>())
        {
            return std::nullopt;
        }
        const auto& r = v->as<Value::Record>();
        if (r.values.size() != 2 || !r.values[0].is<std::int64_t>() || !r.values[1].is<std::int64_t>() || r.values[1].as<std::int64_t>() == 0)
        {
            return std::nullopt;
        }
        return Rational(r.values[0].as<std::int64_t>(), r.values[1].as<std::int64_t>());
    }

    [[nodiscard]] auto property(ObjectId id, std::string_view cls, std::string_view name) const -> const Property*
    {
        const auto* def = model_.findProperty(cls, name);
        return def == nullptr || id >= doc_.objectCount() ? nullptr : doc_.object(id).find(def->pid);
    }

    [[nodiscard]] auto child(ObjectId id, std::string_view cls, std::string_view name) const -> std::optional<ObjectId>
    {
        const auto* p = property(id, cls, name);
        const auto* s = p == nullptr ? nullptr : std::get_if<StrongRefProperty>(&p->payload);
        return s == nullptr ? std::nullopt : std::optional(s->object);
    }

    [[nodiscard]] auto children(ObjectId id, std::string_view cls, std::string_view name) const -> std::vector<ObjectId>
    {
        const auto* p = property(id, cls, name);
        if (p == nullptr)
        {
            return {};
        }
        if (const auto* v = std::get_if<StrongRefVectorProperty>(&p->payload))
        {
            return v->objects;
        }
        if (const auto* s = std::get_if<StrongRefSetProperty>(&p->payload))
        {
            return s->objects;
        }
        return {};
    }

    [[nodiscard]] auto weak(ObjectId id, std::string_view cls, std::string_view name) const -> std::optional<ObjectId>
    {
        const auto* p = property(id, cls, name);
        const auto* w = p == nullptr ? nullptr : std::get_if<WeakRefProperty>(&p->payload);
        return w == nullptr ? std::nullopt : doc_.resolveWeak(w->tag, w->key);
    }

    [[nodiscard]] auto weakKey(ObjectId id, std::string_view cls, std::string_view name) const -> std::optional<Auid>
    {
        const auto* p = property(id, cls, name);
        const auto* w = p == nullptr ? nullptr : std::get_if<WeakRefProperty>(&p->payload);
        if (w == nullptr || w->key.size() != 16)
        {
            return std::nullopt;
        }
        return Auid::fromStored(std::span<const std::byte, 16>(w->key.data(), 16), doc_.object(id).bigEndian());
    }

    [[nodiscard]] auto className(ObjectId id) const -> std::string
    {
        const auto* cls = doc_.classOf(id);
        return cls != nullptr ? cls->name : std::string("?");
    }

    [[nodiscard]] auto definitionName(std::optional<ObjectId> definition) const -> std::string
    {
        return definition ? string(*definition, "DefinitionObject", "Name") : std::string{};
    }

    /// True for an Avid/Pro Tools "Audio Channel Combiner": an OperationGroup whose inputs are the channels of one
    /// multichannel clip, in channel order.
    [[nodiscard]] auto isChannelCombiner(ObjectId id) const -> bool
    {
        if (!isA(id, "OperationGroup"))
        {
            return false;
        }
        if (weakKey(id, "OperationGroup", "Operation") == kChannelCombiner)
        {
            return true;
        }
        return definitionName(weak(id, "OperationGroup", "Operation")) == "Audio Channel Combiner";
    }

    /// Channel count from a slot's Avid `_TRACK_FORMAT` tagged value (2 stereo, 3 5.1, 4 7.1), or 0.
    [[nodiscard]] auto trackFormatChannels(ObjectId slot) const -> std::uint32_t
    {
        for (const auto tag : children(slot, "TimelineMobSlot", "TimelineMobAttributeList"))
        {
            if (string(tag, "TaggedValue", "Name") != "_TRACK_FORMAT")
            {
                continue;
            }
            const auto v = value(tag, "TaggedValue", "Value");
            if (!v || !v->is<Value::Indirect>() || v->as<Value::Indirect>().value.empty())
            {
                return 0;
            }
            const auto& inner = v->as<Value::Indirect>().value.front();
            std::int64_t format = 0;
            if (inner.is<std::int64_t>())
            {
                format = inner.as<std::int64_t>();
            }
            else if (inner.is<std::uint64_t>())
            {
                format = static_cast<std::int64_t>(inner.as<std::uint64_t>());
            }
            switch (format)
            {
                case 2:
                    return 2;
                case 3:
                    return 6;
                case 4:
                    return 8;
                default:
                    return 0;
            }
        }
        return 0;
    }

    static constexpr Auid kChannelCombiner = [] consteval -> Auid {
        using namespace aaf::literals;
        return "6b46dd7a-132d-4856-ab21-8b751d8462ec"_auid;
    }();

    const Document& doc_;
    const MetaModel& model_;
};

/// True if any Identification in the file names Pro Tools as the application that wrote or modified it.
[[nodiscard]] inline auto writtenByProTools(const Document& doc) -> bool
{
    const Access a(doc);
    for (std::size_t i = 0; i < doc.objectCount(); ++i)
    {
        if (a.isA(i, "Identification"))
        {
            const auto product = a.string(i, "Identification", "ProductName");
            if (product.contains("ProTools") || product.contains("Pro Tools"))
            {
                return true;
            }
        }
    }
    return false;
}

enum class RenderedName : std::uint8_t {
    none,
    fade,
    seam,
};

/// Whether a mob name is one Pro Tools gives rendered audio: "Fade " or "Fade 1", "Fade 2"… (fades and crossfades)
/// or "Sample accurate edit" (the frame around a cut that is not frame-aligned).
[[nodiscard]] inline auto renderedName(std::string_view name) -> RenderedName
{
    while (!name.empty() && name.back() == ' ')
    {
        name.remove_suffix(1);
    }
    if (name.starts_with("Fade"))
    {
        auto number = name.substr(4);
        if (number.empty())
        {
            return RenderedName::fade;
        }
        if (number.front() == ' ' && number.size() > 1 && std::ranges::all_of(number.substr(1), [](char c) -> bool { return c >= '0' && c <= '9'; }))
        {
            return RenderedName::fade;
        }
    }
    return name == "Sample accurate edit" ? RenderedName::seam : RenderedName::none;
}

/// One segment of a track, as far as rendered-audio classification needs.
struct RenderedProbe
{
    RenderedName name = RenderedName::none;
    /// A clip (possibly inside effects, or multichannel) with a source.
    bool clip = false;
    std::int64_t start = 0;
    std::int64_t length = 0;
};

/// The `Rendered` role of each segment (see `Rendered`).
[[nodiscard]] inline auto classifyRenderedRoles(std::span<const RenderedProbe> probes) -> std::vector<Rendered>
{
    std::vector<Rendered> roles(probes.size(), Rendered::none);
    const auto ordinary = [&](std::size_t n) -> bool { return probes[n].clip && probes[n].name == RenderedName::none; };
    for (std::size_t n = 0; n < probes.size(); ++n)
    {
        const auto& p = probes[n];
        if (!p.clip || p.name == RenderedName::none)
        {
            continue;
        }
        const bool before = n > 0 && ordinary(n - 1) && probes[n - 1].start + probes[n - 1].length == p.start;
        const bool after = n + 1 < probes.size() && ordinary(n + 1) && p.start + p.length == probes[n + 1].start;
        if (!before && !after)
        {
            roles[n] = Rendered::region;
        }
        else if (p.name == RenderedName::seam)
        {
            roles[n] = Rendered::seam;
        }
        else if (before && after)
        {
            roles[n] = Rendered::crossfade;
        }
        else
        {
            roles[n] = after ? Rendered::fadeIn : Rendered::fadeOut;
        }
    }
    return roles;
}

/// Answers "is this object a `className`?" for many objects, deciding once per distinct class.
class ClassFilter
{
public:
    ClassFilter(const Document& document, std::string_view className) :
        doc_(document),
        target_(document.model().findClassByName(className))
    {
    }

    [[nodiscard]] auto operator()(ObjectId id) const -> bool
    {
        if (target_ == nullptr || id >= doc_.objectCount())
        {
            return false;
        }
        const auto& cls = doc_.object(id).classId;
        if (const auto it = known_.find(cls); it != known_.end())
        {
            return it->second;
        }
        return known_.emplace(cls, doc_.model().isA(cls, target_->id)).first->second;
    }

private:
    const Document& doc_;
    const ClassDef* target_;
    mutable std::unordered_map<Auid, bool> known_;
};

}
