class_name Synth
extends Node

const RATE := 22050
const TRACKS := [preload("res://music/glasswater.ogg"), preload("res://music/saffron.ogg"), preload("res://music/ion.ogg")]
const SONGS := ["Saltlight", "Mirage Run", "Tidal Circuit"]
const CHORDS := [[38, 45, 52, 53, 57], [34, 41, 48, 53, 57], [41, 48, 52, 57, 60], [36, 43, 50, 55, 60]]
const MOTIF := [1, 3, 2, 4, 1, 2, 3, 2, 3, 4, 2, 1, 4, 2, 1, 3]
var effects := 0.7
var music := 0.4
var _engine: Array[AudioStreamPlayer] = []
var _wind: AudioStreamPlayer
var _skid: AudioStreamPlayer
var _voices: Array[AudioStreamPlayer] = []
var _notes: Array[AudioStreamPlayer] = []
var _race_music := AudioStreamPlayer.new()
var _samples := {}
var _voice := 0
var _step := 0
var _time := 0.0
var _rng := RandomNumberGenerator.new()
var _count := -1
var _gate := 1
var _hit := false
var _turbo := false
var _headless := DisplayServer.get_name() == "headless"


func _ready() -> void:
	_rng.seed = 15693
	add_child(_race_music)
	if _headless:
		return
	for kind in ["engine", "wind", "skid", "click", "bell", "hit", "bass", "pluck", "kick", "hat"]:
		_samples[kind] = _wave(kind)
	for i in 2:
		_engine.append(_loop("engine"))
	_wind = _loop("wind")
	_skid = _loop("skid")
	for i in 6:
		var player := AudioStreamPlayer.new()
		add_child(player)
		_voices.append(player)
	for i in 8:
		var player := AudioStreamPlayer.new()
		add_child(player)
		_notes.append(player)


func _wave(kind: String) -> AudioStreamWAV:
	var looping := kind in ["engine", "wind", "skid"]
	var count := RATE if looping else int(RATE * (0.54 if kind in ["bell", "pluck", "bass"] else 0.17))
	var data := PackedByteArray()
	data.resize(count * 2)
	var noise := 0.0
	for i in count:
		var t := float(i) / RATE
		var v := t * TAU
		var sample := 0.0
		noise = lerpf(noise, _rng.randf_range(-1, 1), 0.064 if kind == "wind" else 0.33)
		match kind:
			"engine":
				var phase := v * 70.0 + 0.28 * sin(v * 35.0)
				sample = 0.377 * sin(phase) + 0.19 * sin(phase * 2) + 0.117 * sin(phase * 4)
				sample += 0.09 * sin(phase * 6) + 0.106 * sin(v * 106.0) + 0.089 * noise
			"wind":
				sample = noise * 1.6
			"skid":
				sample = noise * 0.67 + 0.16 * sin(1062 * v + 47 * sin(5.0 * v))
			"click":
				sample = sin(v * 737) * exp(-47 * t)
			"bell":
				sample = (0.67 * sin(v * 523.25) + 0.22 * sin(v * 1046.5)) * exp(-8 * t)
			"hit":
				sample = (noise + sin(v * 78.0) * 0.47) * exp(-22 * t)
			"bass":
				sample = (0.71 * sin(v * 65.406) + 0.22 * sin(v * 130.812)) * exp(-6.7 * t)
			"pluck":
				sample = (0.52 * sin(v * 261.63) + 0.23 * sin(v * 524.9) + 0.14 * sin(v * 785)) * exp(-6.0 * t)
			"kick":
				sample = sin(v * 50.0 + 28 * (1 - exp(-34.0 * t))) * exp(-16.0 * t)
			"hat":
				sample = (noise - _rng.randf_range(-0.23, 0.23)) * exp(-33.0 * t)
		if not looping:
			sample *= clampf(t * 500.0, 0.0, 1.0) * minf(1.0, (count - i) / 220.0)
		data.encode_s16(i * 2, int(clampf(sample, -1, 1) * 30000.0))
	var stream := AudioStreamWAV.new()
	stream.format = AudioStreamWAV.FORMAT_16_BITS
	stream.mix_rate = RATE
	stream.data = data
	if looping:
		stream.loop_mode = AudioStreamWAV.LOOP_FORWARD
		stream.loop_end = count
	return stream


func _loop(kind: String) -> AudioStreamPlayer:
	var player := AudioStreamPlayer.new()
	add_child(player)
	player.stream = _samples[kind]
	player.volume_db = -80.0
	player.play()
	return player


func cue(kind := "click", pitch := 1.0, gain := 0.33) -> void:
	if effects == 0 or _headless:
		return
	var player := _voices[_voice]
	_voice = (_voice + 1) % _voices.size()
	player.stream = _samples[kind]
	player.pitch_scale = pitch
	player.volume_db = linear_to_db(maxf(0.0001, effects * gain))
	player.play()


func _note(voice: int, kind: String, pitch: float, gain: float) -> void:
	var player := _notes[voice]
	player.stream = _samples[kind]
	player.pitch_scale = pitch
	player.volume_db = linear_to_db(maxf(0.0001, music * gain))
	player.play()


func _beat() -> void:
	var n := _step % 16
	var chord: Array = CHORDS[(_step / 16) % 4]
	if n % 4 == 0:
		_note(0, "kick", 1.0, 0.46)
	if n % 4 == 2:
		_note(1, "hat", 1.0, 0.21)
	if n in [0, 3, 6, 8, 11, 14]:
		_note(2, "bass", pow(2.0, (chord[0] - 36.0 + (7 if n == 14 else 0)) / 12.0), 0.435)
	if n in [0, 3, 6, 10, 14]:
		var note: int = chord[MOTIF[(_step / 2 + n) % 16]] + (12 if _step % 128 >= 64 else 0)
		_note(3 + n % 5, "pluck", pow(2.0, (note - 60) / 12.0), 0.29)
	_step += 1


func update(dt: float, race: Race, seats: Array[int], live: bool) -> void:
	if _headless:
		return
	if race and not race.complete and music > 0:
		var track: AudioStreamOggVorbis = TRACKS[race.circuit.index]
		if _race_music.stream != track or not _race_music.playing:
			for note in _notes:
				note.stop()
			_race_music.stream = track
			_race_music.play()
		_race_music.volume_db = linear_to_db(music * 0.79)
		_race_music.stream_paused = not live
	else:
		if _race_music.playing:
			_race_music.stop()
		if music == 0.0:
			for note in _notes:
				note.stop()
		elif not race or race.complete:
			_time -= dt
			if _time < 0.0:
				_time = 15.0 / 111.0
				_beat()
	var speed := 0.0
	var slide := false
	var boost := false
	for i in 2:
		var player := _engine[i]
		if not live or i >= seats.size():
			player.volume_db = -80
			continue
		var car := race.cars[seats[i]]
		speed = maxf(speed, car.speed)
		slide = slide or car.drift > 0.0
		boost = boost or car.boosting
		var ratio := clampf(car.speed / 71.0, 0.0, 1.25)
		var gear := mini(5, int(ratio * 5.2))
		var target := 0.75 + ratio * 1.3 + (ratio * 5.2 - gear) * 0.91
		if car.command.y > 0.1 and race.clock < 0:
			target += 0.72
		player.pitch_scale = lerpf(player.pitch_scale, target, 1.0 - exp(-11 * dt))
		var gain := (0.14 + ratio * 0.294) / seats.size()
		player.volume_db = linear_to_db(maxf(0.0001, gain * effects))
	_wind.volume_db = linear_to_db(maxf(0.0001, effects * (speed * 0.003 + (0.33 if boost else 0.0))))
	_skid.volume_db = linear_to_db(maxf(0.0001, effects * (0.24 if slide else 0.0)))
	if live:
		var primary := race.cars[seats[0]]
		var countdown := maxi(0, ceili(-race.clock))
		if _count != countdown and countdown <= 3:
			cue("bell", 1.67 if countdown == 0 else 0.83, 0.55)
		if _gate < primary.next_gate:
			cue("bell", 1.5 if primary.laps_done() > 0 and (primary.next_gate - 1) % Circuit.GATES == 0 else 1.0)
		if primary.impact > 0.0 and not _hit:
			cue("hit", 0.92, 0.7)
		if boost and not _turbo:
			cue("hat", 0.62, 0.61)
		_count = countdown
		_gate = primary.next_gate
		_hit = primary.impact > 0
		_turbo = boost
	else:
		_count = -1
		_gate = 1
