// A separate controller preset for rapidly rating the selected library crate.
var KeyboardDiscovery = {started: false, busy: false, awaitingTrack: false, timer: null, request: 0};
KeyboardDiscovery.pulse = function(group, control) {
    engine.setValue(group, control, 1);
    engine.setValue(group, control, 0);
};
KeyboardDiscovery.init = function() {
    engine.makeConnection('[Channel1]', 'track_loaded', function(value) {
        if (value && KeyboardDiscovery.awaitingTrack) {
            KeyboardDiscovery.awaitingTrack = false;
            engine.beginTimer(350, KeyboardDiscovery.previewLoaded, true);
        }
    });
};
KeyboardDiscovery.shutdown = function() {
    if (KeyboardDiscovery.timer) engine.stopTimer(KeyboardDiscovery.timer);
};
KeyboardDiscovery.previewLoaded = function() {
    if (!KeyboardDiscovery.busy || !engine.getValue('[Channel1]', 'track_loaded')) return;
    var length = engine.getValue('[Channel1]', 'track_samples');
    if (length <= 0) { KeyboardDiscovery.busy = false; return; }
    var target = length / 2, nearest = -1, distance = Infinity;
    for (var i = 1; i <= 8; i++) {
        var cue = engine.getValue('[Channel1]', 'hotcue_' + i + '_position');
        if (cue >= 0 && cue < length && Math.abs(cue - target) < distance) {
            nearest = cue;
            distance = Math.abs(cue - target);
        }
    }
    engine.setValue('[Channel1]', 'playposition', (nearest >= 0 ? nearest : target) / length);
    engine.setValue('[Channel1]', 'play', 1);
    KeyboardDiscovery.busy = false;
};
KeyboardDiscovery.load = function(moveNext) {
    KeyboardDiscovery.busy = true;
    var request = ++KeyboardDiscovery.request;
    engine.setValue('[Channel1]', 'play', 0);
    if (moveNext) KeyboardDiscovery.pulse('[Playlist]', 'SelectNextTrack');
    KeyboardDiscovery.timer = engine.beginTimer(250, function() {
        KeyboardDiscovery.awaitingTrack = true;
        KeyboardDiscovery.pulse('[Channel1]', 'LoadSelectedTrack');
        // A rejected load must not leave the controller permanently locked.
        KeyboardDiscovery.timer = engine.beginTimer(4000, function() {
            if (KeyboardDiscovery.awaitingTrack && KeyboardDiscovery.request === request) {
                KeyboardDiscovery.awaitingTrack = false;
                KeyboardDiscovery.busy = false;
            }
        }, true);
    }, true);
};
KeyboardDiscovery.pad = function(channel, control, value) {
    if (!value || control > 7 || KeyboardDiscovery.busy) return;
    if (control === 5 || control === 7) {
        var samples = engine.getValue('[Channel1]', 'track_samples');
        var rate = engine.getValue('[Channel1]', 'track_samplerate');
        if (engine.getValue('[Channel1]', 'track_loaded') && samples > 0 && rate > 0) {
            var position = engine.getValue('[Channel1]', 'playposition');
            var current = position * samples;
            var margin = 0.15 * 2 * rate;
            var candidate = control === 5 ? -1 : samples + 1;
            for (var cueNumber = 1; cueNumber <= 16; cueNumber++) {
                var cue = engine.getValue('[Channel1]', 'hotcue_' + cueNumber + '_position');
                if (cue < 0 || cue >= samples) continue;
                if (control === 5 && cue < current - margin && cue > candidate) candidate = cue;
                if (control === 7 && cue > current + margin && cue < candidate) candidate = cue;
            }
            var hasCue = candidate >= 0 && candidate <= samples;
            var destination = hasCue ? candidate / samples : position + (control === 5 ? -1 : 1) * 30 * 2 * rate / samples;
            engine.setValue('[Channel1]', 'playposition', Math.max(0, Math.min(1, destination)));
        }
        return;
    }
    if (!KeyboardDiscovery.started) {
        KeyboardDiscovery.started = true;
        KeyboardDiscovery.load(false);
        return;
    }
    if (!engine.getValue('[Channel1]', 'track_loaded')) return;
    KeyboardDiscovery.busy = true;
    if (control < 5) {
        // Reset relative rating then apply 1–5 stars to the loaded track.
        for (var i = 0; i < 5; i++) KeyboardDiscovery.pulse('[Channel1]', 'stars_down');
        for (var j = 0; j <= control; j++) KeyboardDiscovery.pulse('[Channel1]', 'stars_up');
    }
    // Allow Mixxx's UI thread to apply the rating before replacing the track.
    KeyboardDiscovery.timer = engine.beginTimer(400, function() { KeyboardDiscovery.load(true); }, true);
};
