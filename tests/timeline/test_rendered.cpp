#include "fixtures.hpp"

#include <aaf/edit/operations.hpp>
#include <aaf/edit/session.hpp>
#include <aaf/timeline/edit.hpp>
#include <aaf/timeline/timeline.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <random>

using namespace aaf;
using namespace aaf::timeline;
using namespace aaf::test;

namespace
{

constexpr std::string_view kFrameAligned = "protools/multichannel_frame_aligned.aaf";
constexpr std::string_view kSampleAccurate = "protools/multichannel_wav.aaf";

auto openSession(std::string_view file) -> edit::Session
{
    auto s = edit::Session::open(fixturesDir() / file);
    REQUIRE(s);
    return std::move(*s);
}

auto composition(const Document& doc) -> MobTimeline
{
    const Projector projector(doc);
    const auto mobs = projector.mobs();
    const auto it = std::ranges::find_if(mobs, [](const MobSummary& m) { return m.kind == MobKind::composition; });
    REQUIRE(it != mobs.end());
    auto t = projector.project(it->object);
    REQUIRE(t);
    return std::move(*t);
}

auto track(const MobTimeline& t, std::string_view name) -> Track
{
    const auto it = std::ranges::find_if(t.tracks, [&](const Track& tr) { return tr.name == name; });
    REQUIRE(it != t.tracks.end());
    return *it;
}

auto named(const Track& t, std::string_view label) -> Item
{
    const auto it = std::ranges::find_if(t.items, [&](const Item& i) { return i.label == label; });
    REQUIRE(it != t.items.end());
    return *it;
}

auto rendered(const Track& t, Rendered role) -> Item
{
    const auto it = std::ranges::find_if(t.items, [&](const Item& i) { return i.rendered == role; });
    REQUIRE(it != t.items.end());
    return *it;
}

auto clips(const Track& t) -> std::vector<Item>
{
    std::vector<Item> out;
    std::ranges::copy_if(t.items, std::back_inserter(out), [](const Item& i) { return i.kind != ItemKind::filler; });
    return out;
}

auto errorCount(const Document& doc) -> std::size_t
{
    return static_cast<std::size_t>(std::ranges::count(validate(doc), Diagnostic::Severity::error, &Diagnostic::severity));
}

auto startTime(const Document& doc, ObjectId clip) -> std::int64_t
{
    return doc.value(clip, "SourceClip", "StartTime")->as<std::int64_t>();
}

}

TEST_CASE("Rendered fades and seams are classified by their neighbours", "[timeline][rendered]")
{
    {
        auto session = openSession(kFrameAligned);
        const auto t = composition(session.document());
        CHECK(named(track(t, "mono"), "Fade ").rendered == Rendered::crossfade);
        CHECK(named(track(t, "stereo"), "Fade ").rendered == Rendered::crossfade);
        CHECK(named(track(t, "5.1"), "Fade ").rendered == Rendered::fadeIn);
        CHECK(named(track(t, "mono"), "mono_01-02").rendered == Rendered::none);
        CHECK(to_string(Rendered::fadeIn) == "fadeIn");
    }
    {
        auto session = openSession(kSampleAccurate);
        const auto t = composition(session.document());
        const auto stereo = track(t, "stereo");
        CHECK(std::ranges::count(stereo.items, Rendered::seam, &Item::rendered) == 2);
        CHECK(std::ranges::count(stereo.items, Rendered::region, &Item::rendered) == 2);
    }
    {
        auto session = edit::Session::open(fixturesDir() / "aafsdk/test/com/MemoryLeakTest/RealWorldSample1.aaf");
        REQUIRE(session);
        const Projector projector(session->document());
        for (const auto& m : projector.mobs())
        {
            const auto projected = projector.project(m.object);
            REQUIRE(projected);
            for (const auto& tr : projected->tracks)
            {
                CHECK(std::ranges::all_of(tr.items, [](const Item& i) { return i.rendered == Rendered::none; }));
            }
        }
    }
}

TEST_CASE("Removing a crossfade gives its length to the clips around it", "[timeline][rendered][edit]")
{
    auto session = openSession(kFrameAligned);
    const auto& doc = session.document();
    const auto mono = track(composition(doc), "mono");
    const auto out = named(mono, "mono_01-02");
    const auto in = named(mono, "mono_01-03");
    const auto fade = named(mono, "Fade ");
    std::vector<std::string> warnings;
    REQUIRE(session.execute("remove fade", [&](edit::Transaction& tx) { return ops::removeFade(tx, fade.object, &warnings); }));
    CHECK(errorCount(doc) == 0);
    CHECK(warnings == std::vector<std::string>{ "Replaced a rendered crossfade with a cut." });
    const auto after = track(composition(doc), "mono");
    CHECK(after.length == mono.length);
    CHECK(std::ranges::none_of(after.items, [](const Item& i) { return i.label == "Fade "; }));
    const auto outAfter = named(after, "mono_01-02");
    const auto inAfter = named(after, "mono_01-03");
    CHECK(outAfter.length == out.length + fade.length - fade.length / 2);
    CHECK(inAfter.start == in.start - fade.length / 2);
    CHECK(outAfter.start + outAfter.length == inAfter.start);
}

TEST_CASE("Removing a multichannel fade-in extends every channel of its clip", "[timeline][rendered][edit][multichannel]")
{
    auto session = openSession(kFrameAligned);
    const auto& doc = session.document();
    const auto surround = track(composition(doc), "5.1");
    const auto fade = rendered(surround, Rendered::fadeIn);
    const auto clip = named(surround, "5.1_01-01");
    std::vector<std::int64_t> starts;
    for (const auto channel : clip.channels)
    {
        starts.push_back(startTime(doc, channel));
    }
    REQUIRE(session.execute("lift fade", [&](edit::Transaction& tx) { return ops::lift(tx, fade.object); }));
    CHECK(errorCount(doc) == 0);
    const auto after = named(track(composition(doc), "5.1"), "5.1_01-01");
    CHECK(after.start == fade.start);
    CHECK(after.length == clip.length + fade.length);
    for (std::size_t c = 0; c < after.channels.size(); ++c)
    {
        CHECK(startTime(doc, after.channels[c]) == starts[c] - fade.length);
    }
}

TEST_CASE("Lifting a clip replaces its crossfade with a cut first", "[timeline][rendered][edit]")
{
    auto session = openSession(kFrameAligned);
    const auto& doc = session.document();
    const auto stereo = track(composition(doc), "stereo");
    const auto incoming = named(stereo, "stereo_02-01");
    std::vector<std::string> warnings;
    REQUIRE(session.execute("lift", [&](edit::Transaction& tx) { return ops::lift(tx, incoming.object, &warnings); }));
    CHECK(errorCount(doc) == 0);
    CHECK(warnings.size() == 1);
    const auto after = track(composition(doc), "stereo");
    CHECK(after.length == stereo.length);
    CHECK(std::ranges::none_of(after.items, [](const Item& i) { return i.rendered != Rendered::none || i.label == "stereo_02-01"; }));
}

TEST_CASE("Trimming next to a fade keeps the requested edge", "[timeline][rendered][edit]")
{
    auto session = openSession(kFrameAligned);
    const auto& doc = session.document();
    const auto mono = track(composition(doc), "mono");
    const auto out = named(mono, "mono_01-02");
    const auto edge = out.start + out.length;
    REQUIRE(session.execute("trim", [&](edit::Transaction& tx) { return ops::trim(tx, out.object, ops::Edge::tail, -1, false); }));
    CHECK(errorCount(doc) == 0);
    const auto after = track(composition(doc), "mono");
    const auto outAfter = named(after, "mono_01-02");
    CHECK(outAfter.start + outAfter.length == edge - 1);
    CHECK(named(after, "mono_01-03").start == edge - 1);
    CHECK(after.length == mono.length);
}

TEST_CASE("Edits that would break rendered audio are refused", "[timeline][rendered][edit]")
{
    {
        auto session = openSession(kFrameAligned);
        const auto& doc = session.document();
        const auto mono = track(composition(doc), "mono");
        const auto out = named(mono, "mono_01-02");
        const auto split = session.execute("split", [&](edit::Transaction& tx) -> Result<void> {
            auto r = ops::split(tx, mono.slot, out.start + 1);
            return r ? Result<void>{} : Result<void>(std::unexpected(r.error()));
        });
        CHECK(split);
        CHECK(named(track(composition(doc), "mono"), "Fade ").rendered == Rendered::crossfade);
        const auto in = named(track(composition(doc), "mono"), "mono_01-03");
        const auto overwrite = session.execute("overwrite", [&](edit::Transaction& tx) -> Result<void> {
            auto r = ops::placeClip(tx, mono.slot, in.start, *in.source->mob, in.source->slotId, in.source->startTime, in.length, false);
            return r ? Result<void>{} : Result<void>(std::unexpected(r.error()));
        });
        REQUIRE_FALSE(overwrite);
        CHECK(overwrite.error().message.contains("rendered"));
        const auto ripple = session.execute("ripple", [&](edit::Transaction& tx) { return ops::rippleDelete(tx, named(track(composition(doc), "mono"), "Fade ").object); });
        CHECK_FALSE(ripple);
    }
    {
        auto session = openSession(kSampleAccurate);
        const auto& doc = session.document();
        const auto stereo = track(composition(doc), "stereo");
        const auto region = rendered(stereo, Rendered::region);
        const auto lifted = session.execute("lift", [&](edit::Transaction& tx) { return ops::lift(tx, region.object); });
        REQUIRE_FALSE(lifted);
        CHECK(lifted.error().message.contains("several frames"));
        const auto clip = named(stereo, "stereo_01-01");
        const auto trimmed = session.execute("trim", [&](edit::Transaction& tx) { return ops::trim(tx, clip.object, ops::Edge::tail, -1, true); });
        REQUIRE_FALSE(trimmed);
        CHECK(trimmed.error().message.contains("cannot be replaced by a cut"));
        CHECK(errorCount(doc) == 0);
    }
}

namespace
{

auto sampleAccurateMobs(const Document& doc) -> std::size_t
{
    const auto mobs = Projector(doc).mobs();
    return static_cast<std::size_t>(std::ranges::count(mobs, std::string{ "Sample accurate edit" }, &MobSummary::name));
}

auto removeAll(edit::Session& session) -> ops::SampleAccurateEditReport
{
    ops::SampleAccurateEditReport report;
    REQUIRE(session.execute("remove sample-accurate edits", [&](edit::Transaction& tx) -> Result<void> {
        auto r = ops::removeSampleAccurateEdits(tx);
        if (!r)
        {
            return std::unexpected(r.error());
        }
        report = *r;
        return {};
    }));
    return report;
}

}

TEST_CASE("Removing every sample-accurate edit cuts seams, silences the rest and deletes their mobs", "[timeline][rendered][edit][batch]")
{
    auto session = openSession(kSampleAccurate);
    const auto& doc = session.document();
    const auto before = composition(doc);
    REQUIRE(sampleAccurateMobs(doc) == 60);
    const auto report = removeAll(session);
    CHECK(report.cuts == 10);
    CHECK(report.silenced == 7);
    CHECK(report.mobsDeleted == 180);
    CHECK(report.essenceDeleted == 0);
    CHECK(errorCount(doc) == 0);
    CHECK(sampleAccurateMobs(doc) == 0);
    const auto after = composition(doc);
    for (const auto& t : after.tracks)
    {
        CHECK(std::ranges::none_of(t.items, [](const Item& i) { return i.label == "Sample accurate edit"; }));
        CHECK(t.length == track(before, t.name).length);
    }
    const auto mono = track(after, "mono");
    CHECK(named(mono, "mono_01-01").start == 8);
    CHECK(named(mono, "mono_01-01").length == 7);
    CHECK(named(mono, "mono_02").start == 18);
    CHECK(named(mono, "mono_02").length == 4);
    CHECK(named(mono, "mono_03-01 (clip gain)").length == 1);
    CHECK(named(track(after, "5.1"), "5.1_01-02").start == 7);
    CHECK(named(track(after, "5.1"), "5.1_01-02").length == 3);
    CHECK(clips(track(after, "stereo")).size() == 1);

    REQUIRE(session.undo());
    CHECK(composition(doc).tracks == before.tracks);
    CHECK(sampleAccurateMobs(doc) == 60);
}

TEST_CASE("Removing sample-accurate edits deletes their embedded essence and is idempotent", "[timeline][rendered][edit][batch]")
{
    auto session = openSession("protools/multichannel_embedded.aaf");
    const auto report = removeAll(session);
    CHECK(report.cuts + report.silenced == 17);
    CHECK(report.mobsDeleted == 180);
    CHECK(report.essenceDeleted == 60);
    CHECK(errorCount(session.document()) == 0);
    const auto steps = session.history().size();
    const auto again = removeAll(session);
    CHECK(again.cuts + again.silenced + again.mobsDeleted + again.essenceDeleted == 0);
    CHECK(session.history().size() == steps);
}

TEST_CASE("Removing sample-accurate edits from a file without any changes nothing", "[timeline][rendered][edit][batch]")
{
    auto session = openSession(kFrameAligned);
    const auto report = removeAll(session);
    CHECK(report.cuts + report.silenced + report.mobsDeleted + report.essenceDeleted == 0);
    CHECK(session.history().empty());
}

namespace
{

auto convertAll(edit::Session& session) -> ops::FadeConversionReport
{
    ops::FadeConversionReport report;
    const auto ran = session.execute("convert rendered fades", [&](edit::Transaction& tx) -> Result<void> {
        auto r = ops::convertRenderedFades(tx);
        if (!r)
        {
            return std::unexpected(r.error());
        }
        report = *r;
        return {};
    });
    INFO((ran ? std::string{} : ran.error().message));
    REQUIRE(ran);
    return report;
}

auto transitions(const Track& t) -> std::vector<Item>
{
    std::vector<Item> out;
    std::ranges::copy_if(t.items, std::back_inserter(out), [](const Item& i) { return i.kind == ItemKind::transition; });
    return out;
}

auto fadeMobs(const Document& doc) -> std::size_t
{
    const auto mobs = Projector(doc).mobs();
    return static_cast<std::size_t>(std::ranges::count_if(mobs, [](const MobSummary& m) { return m.name.starts_with("Fade"); }));
}

auto layout(const MobTimeline& t) -> std::vector<std::string>
{
    std::vector<std::string> out;
    for (const auto& tr : t.tracks)
    {
        for (const auto& i : tr.items)
        {
            out.push_back(std::format("{} {} {} {} {} {}", tr.slotId, to_string(i.kind), i.start, i.length, i.label, i.source ? i.source->startTime : -1));
        }
    }
    return out;
}

auto reopen(edit::Session& session) -> Document
{
    const auto path = std::filesystem::temp_directory_path() / std::format("aaf-fades-{}.aaf", std::random_device{}());
    REQUIRE(session.save(path));
    auto reopened = Document::open(path);
    std::filesystem::remove(path);
    REQUIRE(reopened);
    return std::move(*reopened);
}

}

TEST_CASE("Rendered fades become Audio Dissolve transitions over the clips' handles", "[timeline][rendered][edit][batch]")
{
    auto session = openSession(kFrameAligned);
    const auto& doc = session.document();
    const auto before = composition(doc);
    const auto fadesBefore = fadeMobs(doc);
    REQUIRE(fadesBefore > 0);
    const auto report = convertAll(session);
    CHECK(report.converted == 3);
    CHECK(report.shortened + report.cuts + report.kept == 0);
    CHECK(report.notes.empty());
    CHECK(report.mobsDeleted >= fadesBefore);
    CHECK(fadeMobs(doc) == 0);
    CHECK(errorCount(doc) == 0);

    const auto after = composition(doc);
    for (const auto& t : after.tracks)
    {
        CHECK(t.length == track(before, t.name).length);
        CHECK(std::ranges::none_of(t.items, [](const Item& i) { return i.rendered != Rendered::none; }));
    }
    const auto mono = track(after, "mono");
    REQUIRE(transitions(mono).size() == 1);
    CHECK(transitions(mono).front().label == "Audio Dissolve");
    CHECK(transitions(mono).front().start == named(track(before, "mono"), "Fade ").start);
    CHECK(transitions(mono).front().length == 1);
    CHECK(named(mono, "mono_01-02").length == 3);
    CHECK(named(mono, "mono_01-03").start == named(track(before, "mono"), "Fade ").start);
    const auto incoming = named(mono, "mono_01-03");
    REQUIRE(incoming.source);
    CHECK(incoming.source->startTime == 3);
    CHECK(transitions(track(after, "stereo")).size() == 1);
    const auto surround = track(after, "5.1");
    REQUIRE(transitions(surround).size() == 1);
    CHECK(surround.items.at(1).kind == ItemKind::transition);
    CHECK(surround.items.at(0).kind == ItemKind::filler);

    const auto saved = reopen(session);
    CHECK(errorCount(saved) == 0);
    CHECK(layout(composition(saved)) == layout(after));

    REQUIRE(session.undo());
    CHECK(composition(doc).tracks == before.tracks);
    CHECK(fadeMobs(doc) == fadesBefore);
}

TEST_CASE("Rendered fades are shortened, cut or kept when the handles are short", "[timeline][rendered][edit][batch]")
{
    auto session = openSession("protools/split_mono_linked.aaf");
    const auto& doc = session.document();
    const auto before = composition(doc);
    const auto stereoLeft = std::ranges::find_if(before.tracks, [](const Track& t) { return std::ranges::any_of(t.items, [](const Item& i) { return i.label == "Fade 1"; }); });
    REQUIRE(stereoLeft != before.tracks.end());
    const auto fade = named(*stereoLeft, "Fade 1");
    REQUIRE(fade.rendered == Rendered::crossfade);
    const auto incoming = std::ranges::find_if(stereoLeft->items, [&](const Item& i) { return i.start == fade.start + fade.length; });
    REQUIRE(incoming != stereoLeft->items.end());
    const auto shortBy = fade.length / 4;
    REQUIRE(session.execute("shorten handle", [&](edit::Transaction& tx) -> Result<void> {
        return edit::setProperty(tx, *incoming->clip, doc.model().findProperty("SourceClip", "StartTime")->pid, Value(fade.length - shortBy));
    }));

    const auto report = convertAll(session);
    CHECK(report.shortened >= 1);
    CHECK(report.converted + report.shortened + report.cuts + report.kept == 8);
    CHECK(std::ranges::any_of(report.notes, [&](const std::string& n) { return n.contains("crossfade shortened") && n.contains(std::format("to {} samples", fade.length - shortBy)); }));
    CHECK(errorCount(doc) == 0);
    const auto after = composition(doc);
    for (const auto& t : after.tracks)
    {
        CHECK(t.length == track(before, t.name).length);
    }
    const auto shortened = std::ranges::find(after.tracks, stereoLeft->slotId, &Track::slotId);
    REQUIRE(transitions(*shortened).size() == 1);
    CHECK(transitions(*shortened).front().length == fade.length - shortBy);
    CHECK(transitions(*shortened).front().start == fade.start + shortBy);
    CHECK(errorCount(reopen(session)) == 0);
}

TEST_CASE("Converting rendered fades in a file without any changes nothing", "[timeline][rendered][edit][batch]")
{
    auto session = openSession(kSampleAccurate);
    const auto report = convertAll(session);
    CHECK(report.converted + report.shortened + report.cuts + report.kept + report.mobsDeleted == 0);
    CHECK(session.history().empty());
}

namespace
{

auto removeAllFades(edit::Session& session) -> ops::FadeRemovalReport
{
    ops::FadeRemovalReport report;
    const auto ran = session.execute("remove fades", [&](edit::Transaction& tx) -> Result<void> {
        auto r = ops::removeRenderedFades(tx);
        if (!r)
        {
            return std::unexpected(r.error());
        }
        report = *r;
        return {};
    });
    INFO((ran ? std::string{} : ran.error().message));
    REQUIRE(ran);
    return report;
}

auto setName(edit::Session& session, ObjectId mob, const std::string& name) -> void
{
    const auto& doc = session.document();
    REQUIRE(session.execute("rename", [&](edit::Transaction& tx) -> Result<void> { return edit::setProperty(tx, mob, doc.model().findProperty("Mob", "Name")->pid, Value(name)); }));
}

}

TEST_CASE("Removing rendered fades leaves cuts with the unfaded audio", "[timeline][rendered][edit][batch]")
{
    auto session = openSession(kFrameAligned);
    const auto& doc = session.document();
    const auto before = composition(doc);
    const auto fade = named(track(before, "mono"), "Fade ");
    const auto report = removeAllFades(session);
    CHECK(report.cuts == 3);
    CHECK(report.silenced == 0);
    CHECK(report.notes.empty());
    CHECK(report.mobsDeleted >= 9);
    CHECK(fadeMobs(doc) == 0);
    CHECK(errorCount(doc) == 0);
    const auto after = composition(doc);
    for (const auto& t : after.tracks)
    {
        CHECK(t.length == track(before, t.name).length);
        CHECK(std::ranges::none_of(t.items, [](const Item& i) { return i.rendered != Rendered::none || i.kind == ItemKind::transition; }));
    }
    const auto mono = track(after, "mono");
    CHECK(named(mono, "mono_01-02").length == 3);
    CHECK(named(mono, "mono_01-03").start == fade.start + fade.length);
    const auto surround = track(after, "5.1");
    const auto fadeIn = named(track(before, "5.1"), "Fade ");
    CHECK(named(surround, "5.1_01-01").start == fadeIn.start);
    CHECK(named(surround, "5.1_01-01").length == named(track(before, "5.1"), "5.1_01-01").length + fadeIn.length);
    CHECK(errorCount(reopen(session)) == 0);

    REQUIRE(session.undo());
    CHECK(composition(doc).tracks == before.tracks);
}

TEST_CASE("Removing rendered fades keeps transitions", "[timeline][rendered][edit][batch]")
{
    auto session = openSession(kFrameAligned);
    REQUIRE(convertAll(session).converted == 3);
    const auto converted = composition(session.document());
    const auto report = removeAllFades(session);
    CHECK(report.cuts + report.silenced + report.mobsDeleted == 0);
    CHECK(layout(composition(session.document())) == layout(converted));
}

TEST_CASE("Removing rendered fades with short handles leaves silence and says where", "[timeline][rendered][edit][batch]")
{
    auto session = openSession("protools/split_mono_linked.aaf");
    const auto& doc = session.document();
    const auto before = composition(doc);
    const auto withFade = std::ranges::find_if(before.tracks, [](const Track& t) { return std::ranges::any_of(t.items, [](const Item& i) { return i.label == "Fade 3"; }); });
    REQUIRE(withFade != before.tracks.end());
    const auto fade = named(*withFade, "Fade 3");
    REQUIRE(fade.rendered == Rendered::fadeIn);
    const auto clip = std::ranges::find_if(withFade->items, [&](const Item& i) { return i.start == fade.start + fade.length; });
    REQUIRE(clip != withFade->items.end());
    const auto handleLeft = fade.length / 4;
    REQUIRE(session.execute("shorten handle", [&](edit::Transaction& tx) -> Result<void> {
        return edit::setProperty(tx, *clip->clip, doc.model().findProperty("SourceClip", "StartTime")->pid, Value(handleLeft));
    }));

    const auto report = removeAllFades(session);
    CHECK(report.silenced == 1);
    CHECK(report.cuts == 7);
    REQUIRE(report.notes.size() == 1);
    CHECK(report.notes.front().contains(std::format("fade-in replaced with {} samples of silence", fade.length - handleLeft)));
    CHECK(errorCount(doc) == 0);
    const auto after = composition(doc);
    for (const auto& t : after.tracks)
    {
        CHECK(t.length == track(before, t.name).length);
    }
    const auto shortened = std::ranges::find(after.tracks, withFade->slotId, &Track::slotId);
    const auto extended = std::ranges::find_if(shortened->items, [](const Item& i) { return i.source && i.source->startTime == 0; });
    REQUIRE(extended != shortened->items.end());
    CHECK(extended->start == fade.start + fade.length - handleLeft);
}

TEST_CASE("Removing rendered fades silences regions made of fades", "[timeline][rendered][edit][batch]")
{
    auto session = openSession(kFrameAligned);
    const auto& doc = session.document();
    const auto mono = track(composition(doc), "mono");
    for (const auto* name : { "mono_01-02", "mono_01-03" })
    {
        const auto mob = Projector(doc).findMob(named(mono, name).source->mobId);
        REQUIRE(mob);
        setName(session, *mob, "Fade ");
    }
    const auto regions = track(composition(doc), "mono");
    REQUIRE(std::ranges::count(regions.items, Rendered::region, &Item::rendered) == 3);
    const auto report = removeAllFades(session);
    CHECK(report.silenced == 3);
    CHECK(errorCount(doc) == 0);
    const auto after = track(composition(doc), "mono");
    CHECK(after.length == mono.length);
    CHECK(std::ranges::none_of(after.items, [](const Item& i) { return i.rendered != Rendered::none; }));
    CHECK(clips(after).size() == clips(mono).size() - 3);
}
