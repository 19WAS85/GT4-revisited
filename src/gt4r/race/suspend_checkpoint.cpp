// The GT4SUSP1 checkpoint's assembly and strict parse (docs/formats/suspend.md). Every consistency rule that does
// not need a live race is enforced here, so the restore path can trust the parts it rebuilds from.

#include "gt4r/race/suspend_checkpoint.h"

namespace gt4r::race::suspend {

namespace {

[[noreturn]] void fail(const char* message) { throw gt3r::FormatError(std::string("GT4SUSP1: ") + message); }
void need(bool ok, const char* message) {
    if (!ok) fail(message);
}

xs::ResumeMetadata make_resume(const WriteMetadata& meta) {
    xs::ResumeMetadata r;
    r.display_title = meta.display;
    r.course_display_label = meta.launch.course;
    r.player_car_display_label = meta.launch.car;
    r.origin = u8(meta.creation_reason);
    return r;
}

xs::Context make_context(const WriteMetadata& meta, u64 checkpoint_tick, u64 race_hash, u32 car_count) {
    xs::Context c;
    c.checkpoint_tick = checkpoint_tick;
    c.steps_per_second = 60; // (the capture validates the run's own rate at restore: StepRate echo in SGLB/SAID/SFLW)
    c.course_label = meta.launch.course;
    c.event_label = meta.launch.race;
    c.player_car_label = meta.launch.car;
    c.player_entry_index = 0; // entry 0 the player's, by the shell's canonical order
    c.car_count = car_count;
    c.laps = meta.launch.laps;
    c.checkpoint_hash = race_hash;
    c.input_prefix_frame_count = meta.step_count;
    c.snapshot_tick = checkpoint_tick;
    c.creation_reason = u8(meta.creation_reason);
    c.generation = meta.generation;
    return c;
}

} // namespace

Bytes write_checkpoint(const sim::suspend::RaceSnapshot& snapshot_state, u64 checkpoint_tick, ByteSpan record,
                       const WriteMetadata& meta, int compression_level, xs::Compression compression) {
    need(!record.empty(), "canonical record empty");
    need(meta.step_count == checkpoint_tick, "step count and snapshot tick disagree");
    need(meta.creation_reason >= 1 && meta.creation_reason <= 3, "creation reason out of range");
    need(!meta.run_id.empty(), "run id empty");
    const u64 race_hash = sim::suspend::snapshot_hash(snapshot_state);
    const Bytes gsnp = sim::suspend::encode_snapshot(snapshot_state, checkpoint_tick, race_hash, 0);
    const xs::Context context = make_context(meta, checkpoint_tick, race_hash, u32(snapshot_state.cars.size()));
    const xs::ResumeMetadata resume = make_resume(meta);

    std::vector<xs::WriteChunk> chunks;
    auto put = [&](xs::ChunkTag tag, Bytes payload, bool compress, bool mandatory = true) {
        xs::WriteChunk c;
        c.type = tag;
        c.compress = compress;
        c.mandatory = mandatory;
        c.decoded = std::move(payload);
        chunks.push_back(std::move(c));
    };
    put(xs::tag("GTID"), xs::encode_identity(meta.identity), false);
    put(xs::tag("GCTX"), xs::encode_context(context), false);
    // GRCP before GSNP: the canonical prefix first, so a reader streaming the container meets the race's causes before
    // its state. Both compress: a long run's log is large and repetitive, the snapshot dense but not random.
    put(xs::tag("GRCP"), Bytes(record.begin(), record.end()), true);
    put(xs::tag("GSNP"), gsnp, true);
    {
        // GRTX: the display line and the run's id, length-prefixed UTF-8.
        xs::Writer w;
        w.str32(meta.display);
        w.str32(meta.run_id);
        put(xs::tag("GRTX"), w.finish(), false);
    }
    put(xs::tag("GLCH"), sim::suspend::encode_launch_shell(meta.launch), true);
    if (!meta.paint.empty()) put(xs::tag("GPNT"), meta.paint, false, false);
    if (!meta.best_run.empty()) put(xs::tag("GBRN"), meta.best_run, true, false);
    if (!meta.ghost.empty()) put(xs::tag("GGHO"), meta.ghost, true, false);
    return xs::write_container(chunks, compression_level, compression, sim::suspend::kGt4Container);
}

Checkpoint parse_checkpoint(ByteSpan file) {
    const xs::Container container = xs::parse_container(file, sim::suspend::kGt4Container);
    Checkpoint out;
    out.identity = xs::parse_identity(container.require(xs::tag("GTID")).payload);
    out.context = xs::parse_context(container.require(xs::tag("GCTX")).payload);
    out.record = container.require(xs::tag("GRCP")).payload;
    need(!out.record.empty(), "canonical record empty");
    out.snapshot = sim::suspend::parse_snapshot(container.require(xs::tag("GSNP")).payload);
    {
        xs::Reader r(container.require(xs::tag("GRTX")).payload);
        out.display = r.str32();
        out.run_id = r.str32();
        r.require_done("GRTX");
    }
    need(!out.run_id.empty(), "run id empty");
    out.launch = sim::suspend::parse_launch_shell(container.require(xs::tag("GLCH")).payload);
    if (const xs::ReadChunk* c = container.find(xs::tag("GPNT"))) out.paint = xs::parse_paint_metadata(c->payload);
    if (const xs::ReadChunk* c = container.find(xs::tag("GBRN"))) out.best_run = c->payload;
    if (const xs::ReadChunk* c = container.find(xs::tag("GGHO"))) out.ghost = c->payload;
    // The consistency the restore path relies on before it spends a reconstruction.
    need(out.context.snapshot_tick == out.snapshot.checkpoint_tick, "snapshot tick mismatch");
    need(out.context.checkpoint_tick == out.snapshot.checkpoint_tick, "context tick mismatch");
    need(out.context.checkpoint_hash == out.snapshot.race_hash, "race hash mismatch");
    need(out.context.checkpoint_hash == sim::suspend::snapshot_hash(out.snapshot.state), "snapshot hash mismatch");
    need(out.context.car_count == out.snapshot.car_count, "car count mismatch");
    need(out.context.input_prefix_frame_count == out.snapshot.checkpoint_tick, "prefix length and snapshot tick disagree");
    need(out.context.creation_reason >= 1 && out.context.creation_reason <= 3, "creation reason out of range");
    if (!out.launch.sequence.empty())
        need(out.launch.entries.empty() || out.launch.entries.size() == out.snapshot.car_count, "entry count mismatch");
    out.resume = xs::ResumeMetadata{};
    out.resume.display_title = out.display;
    out.resume.course_display_label = out.launch.course;
    out.resume.player_car_display_label = out.launch.car;
    out.resume.origin = out.context.creation_reason;
    return out;
}

gt3r::race::suspend::CheckpointProbe probe_checkpoint(ByteSpan file) {
    // The structural scan: directory only, small chunks decoded. Never throws; the store reads the state byte.
    gt3r::race::suspend::CheckpointProbe probe;
    std::vector<xs::DirectoryEntry> directory;
    try {
        directory = xs::parse_container_directory(file, sim::suspend::kGt4Container);
    } catch (const std::exception& e) {
        probe.state = gt3r::race::suspend::CheckpointFileState::Invalid;
        probe.error = e.what();
        return probe;
    }
    for (const xs::DirectoryEntry& entry : directory) {
        if (entry.type != xs::tag("GTID") && entry.type != xs::tag("GCTX") && entry.type != xs::tag("GRTX")) continue;
        try {
            const Bytes payload = xs::decode_container_chunk(file, entry, sim::suspend::kGt4Container);
            if (entry.type == xs::tag("GTID")) probe.identity = xs::parse_identity(payload);
            else if (entry.type == xs::tag("GCTX")) probe.context = xs::parse_context(payload);
            else {
                xs::Reader r(payload);
                xs::ResumeMetadata resume;
                resume.display_title = r.str32();
                r.str32(); // the run id: the store's grouping reads it from the context's generation scope
                resume.origin = probe.context ? probe.context->creation_reason : 3;
                probe.resume = resume;
            }
        } catch (const std::exception&) {
            // A small chunk that does not decode leaves the probe partial: the store treats the file as a failed write.
        }
    }
    probe.state = gt3r::race::suspend::CheckpointFileState::StructurallyValid;
    return probe;
}

} // namespace gt4r::race::suspend
