var TransitionBridge = {};
TransitionBridge.send = function() {
    for (var deck = 1; deck <= 2; deck++) {
        var group = '[Channel' + deck + ']';
        var fields = [deck, engine.getValue(group, 'track_loaded'), engine.getValue(group, 'track_samples'),
            engine.getValue(group, 'track_samplerate'), engine.getValue(group, 'file_key'), engine.getValue(group, 'key')];
        var text = fields.join(',');
        var message = [0xF0, 0x7D];
        for (var i = 0; i < text.length; i++) message.push(text.charCodeAt(i));
        message.push(0xF7);
        midi.sendSysexMsg(message, message.length);
    }
};
TransitionBridge.init = function() { TransitionBridge.send(); TransitionBridge.timer = engine.beginTimer(1000, TransitionBridge.send); };
TransitionBridge.shutdown = function() { if (TransitionBridge.timer) engine.stopTimer(TransitionBridge.timer); };
