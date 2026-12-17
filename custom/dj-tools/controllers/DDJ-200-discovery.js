// A separate controller preset for rapidly rating the selected library crate.
var DDJ200Discovery = {started: false, busy: false, awaitingTrack: false, timer: null, request: 0};
DDJ200Discovery.pulse = function(group, control) {
    engine.setValue(group, control, 1);
    engine.setValue(group, control, 0);
};
DDJ200Discovery.init = function() {
    engine.makeConnection('[Channel1]', 'track_loaded', function(value) {
        if (value && DDJ200Discovery.awaitingTrack) {
            DDJ200Discovery.awaitingTrack = false;
            engine.beginTimer(350, DDJ200Discovery.previewLoaded, true);
        }
    });
    var originalRefresh = DDJ200Loops.refreshDeck;
    DDJ200Loops.refreshDeck = function(group) {
        originalRefresh(group);
        if (DDJ200.vDeckNo[1] === script.deckFromGroup(group)) DDJ200Discovery.lights();
    };
    DDJ200Discovery.lights();
};
DDJ200Discovery.lights = function() {
    for (var i = 0; i < 8; i++) midi.sendShortMsg(0x97, i, 0x7f);
};
DDJ200Discovery.shutdown = function() {
    if (DDJ200Discovery.timer) engine.stopTimer(DDJ200Discovery.timer);
};
DDJ200Discovery.previewLoaded = function() {
    if (!DDJ200Discovery.busy || !engine.getValue('[Channel1]', 'track_loaded')) return;
    var length = engine.getValue('[Channel1]', 'track_samples');
    if (length <= 0) { DDJ200Discovery.busy = false; return; }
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
    DDJ200Discovery.busy = false;
};
DDJ200Discovery.load = function(moveNext) {
    DDJ200Discovery.busy = true;
    var request = ++DDJ200Discovery.request;
    engine.setValue('[Channel1]', 'play', 0);
    if (moveNext) DDJ200Discovery.pulse('[Playlist]', 'SelectNextTrack');
    DDJ200Discovery.timer = engine.beginTimer(250, function() {
        DDJ200Discovery.awaitingTrack = true;
        DDJ200Discovery.pulse('[Channel1]', 'LoadSelectedTrack');
        // A rejected load must not leave the controller permanently locked.
        DDJ200Discovery.timer = engine.beginTimer(4000, function() {
            if (DDJ200Discovery.awaitingTrack && DDJ200Discovery.request === request) {
                DDJ200Discovery.awaitingTrack = false;
                DDJ200Discovery.busy = false;
            }
        }, true);
    }, true);
};
DDJ200Discovery.pad = function(channel, control, value) {
    if (!value || control > 7 || DDJ200Discovery.busy) return;
    if (control === 5 || control === 7) {
        var samples = engine.getValue('[Channel1]', 'track_samples');
        var rate = engine.getValue('[Channel1]', 'track_samplerate');
        if (engine.getValue('[Channel1]', 'track_loaded') && samples > 0 && rate > 0) {
            var fraction = 30 * 2 * rate / samples;
            var position = engine.getValue('[Channel1]', 'playposition');
            engine.setValue('[Channel1]', 'playposition', Math.max(0, Math.min(1,
                position + (control === 5 ? -fraction : fraction))));
        }
        return;
    }
    if (!DDJ200Discovery.started) {
        DDJ200Discovery.started = true;
        DDJ200Discovery.load(false);
        return;
    }
    if (!engine.getValue('[Channel1]', 'track_loaded')) return;
    DDJ200Discovery.busy = true;
    if (control < 5) {
        // Reset relative rating then apply 1–5 stars to the loaded track.
        for (var i = 0; i < 5; i++) DDJ200Discovery.pulse('[Channel1]', 'stars_down');
        for (var j = 0; j <= control; j++) DDJ200Discovery.pulse('[Channel1]', 'stars_up');
    }
    // Allow Mixxx's UI thread to apply the rating before replacing the track.
    DDJ200Discovery.timer = engine.beginTimer(400, function() { DDJ200Discovery.load(true); }, true);
};
