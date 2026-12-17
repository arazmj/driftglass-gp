class_name Lan
extends Node

signal lobby_changed
signal grid_ready(race: Race, local_seat: int)
signal closed(reason: String)

const PORT := 28472
const PROTOCOL := 1
const SNAPSHOT_FIELDS := 20
const TIMEOUT := 12.0
var active := false
var hosting := false
var connecting := false
var loading := false
var roster: Array = []
var track := 0
var laps := 3
var race: Race
var seat := -1
var snapshot_age := 0.0
var _identity: Dictionary
var _epoch := 0
var _timer := 0.0
var _waiting: Array = []
var _silent := PackedFloat32Array()
var _send_tick := 0


func _ready() -> void:
	multiplayer.connected_to_server.connect(_connected)
	multiplayer.peer_disconnected.connect(_peer_left)
	multiplayer.connection_failed.connect(_failed)
	multiplayer.server_disconnected.connect(_server_gone)
	multiplayer.server_relay = false


func host(identity: Dictionary, course: int, rounds: int) -> Error:
	var peer := ENetMultiplayerPeer.new()
	var err := peer.create_server(PORT, Race.MAX_DRIVERS - 1)
	if err != OK:
		return err
	multiplayer.multiplayer_peer = peer
	hosting = true
	active = true
	track = course
	laps = rounds
	roster = [Race.profile(identity.name, identity.model, identity.color, 1)]
	lobby_changed.emit()
	return OK


func join(address: String, identity: Dictionary) -> Error:
	if not address.is_valid_ip_address():
		return ERR_INVALID_PARAMETER
	var peer := ENetMultiplayerPeer.new()
	var err := peer.create_client(address, PORT)
	if err != OK:
		return err
	_identity = identity
	connecting = true
	active = true
	_timer = TIMEOUT
	multiplayer.multiplayer_peer = peer
	return OK


func close(reason := "") -> void:
	if not active:
		return
	active = false
	hosting = false
	connecting = false
	loading = false
	race = null
	seat = -1
	roster = []
	_waiting.clear()
	multiplayer.multiplayer_peer.close()
	multiplayer.multiplayer_peer = OfflineMultiplayerPeer.new()
	closed.emit(reason)


func _process(delta: float) -> void:
	if not active:
		return
	if connecting or loading:
		_timer -= delta
		if _timer <= 0.0:
			if hosting:
				back_to_lobby()
			else:
				_failed()
	elif race and not hosting and not race.complete:
		snapshot_age += delta
		if snapshot_age > TIMEOUT:
			_server_gone()


func _connected() -> void:
	_register.rpc_id(1, PROTOCOL, _identity.name, _identity.model, _identity.color)


func _failed() -> void:
	close("No reply. Check IP and local network access, then retry.")


func _server_gone() -> void:
	close("Host disconnected. You can join again.")


func _peer_left(id: int) -> void:
	if not hosting:
		return
	for i in roster.size():
		if roster[i].peer == id:
			roster.remove_at(i)
			break
	if race:
		_waiting.erase(id)
		loading = not _waiting.is_empty()
		for car in race.cars:
			if car.peer == id and car.racing():
				car.retired = true
	else:
		update_lobby()


@rpc("any_peer", "call_remote", "reliable")
func _register(protocol: int, driver: String, model: int, color: int) -> void:
	if not hosting:
		return
	var id := multiplayer.get_remote_sender_id()
	if race or protocol != PROTOCOL or roster.size() >= Race.MAX_DRIVERS:
		multiplayer.multiplayer_peer.disconnect_peer(id)
		return
	for info in roster:
		if info.peer == id:
			return
	var label := driver.left(12).strip_edges().validate_node_name().replace("\n", " ").replace("\r", " ")
	if label.is_empty() or model not in range(Race.CHASSIS.size()) or color not in range(Race.PAINT.size()):
		multiplayer.multiplayer_peer.disconnect_peer(id)
		return
	var used_colors := []
	var used_names := []
	for info in roster:
		used_colors.append(info.color)
		used_names.append(info.name.to_lower())
	while color in used_colors:
		color = (color + 1) % Race.PAINT.size()
	var base := label.left(10)
	var suffix := 2
	while label.to_lower() in used_names:
		label = "%s %d" % [base, suffix]
		suffix += 1
	roster.append(Race.profile(label, model, color, id))
	update_lobby()


func update_lobby() -> void:
	for info in roster:
		if info.peer != 1:
			_sync_lobby.rpc_id(info.peer, roster, track, laps)
	lobby_changed.emit()


@rpc("authority", "call_remote", "reliable")
func _sync_lobby(entries: Array, course: int, rounds: int) -> void:
	if not active:
		return
	race = null
	connecting = false
	loading = false
	roster = entries
	track = course
	laps = rounds
	lobby_changed.emit()


func back_to_lobby() -> void:
	race = null
	loading = false
	_waiting.clear()
	multiplayer.multiplayer_peer.refuse_new_connections = false
	update_lobby()


func start() -> void:
	if not hosting or race or roster.size() < 2:
		return
	multiplayer.multiplayer_peer.refuse_new_connections = true
	_epoch += 1
	_waiting.clear()
	for info in roster:
		if info.peer != 1:
			_waiting.append(info.peer)
			_load_grid.rpc_id(info.peer, _epoch)
	_prepare()


func _prepare() -> void:
	loading = true
	_timer = TIMEOUT
	snapshot_age = 0.0
	_send_tick = 0
	race = Race.new(Circuit.new(track), roster, "lan", laps, 1)
	_silent.resize(roster.size())
	_silent.fill(0.0)
	for car in race.cars:
		if car.peer == multiplayer.get_unique_id():
			seat = car.slot
	grid_ready.emit(race, seat)


@rpc("authority", "call_remote", "reliable")
func _load_grid(epoch: int) -> void:
	_epoch = epoch
	_prepare()
	_loaded.rpc_id(1, epoch)


@rpc("any_peer", "call_remote", "reliable")
func _loaded(epoch: int) -> void:
	if hosting and loading and epoch == _epoch:
		_waiting.erase(multiplayer.get_remote_sender_id())
		loading = not _waiting.is_empty()


func drive(command: Vector4) -> void:
	if loading or race.complete:
		return
	if not hosting:
		_send_tick += 1
		if _send_tick % 2 == 0:
			_input_frame.rpc_id(1, _epoch, command)
		return
	race.cars[seat].command = command
	for car in race.cars:
		if car.slot != seat:
			_silent[car.slot] += Race.TICK
			if _silent[car.slot] > 0.45:
				car.command = Vector4(0, -0.5, 0, 0)
	race.step()
	if race.complete:
		_final_frame.rpc(_epoch, _pack())
	elif race.tick % 3 == 0:
		_frame.rpc(_epoch, _pack())


@rpc("any_peer", "call_remote", "unreliable_ordered", 1)
func _input_frame(epoch: int, cmd: Vector4) -> void:
	if not hosting or not race or epoch != _epoch or not cmd.is_finite():
		return
	for car in race.cars:
		if car.peer == multiplayer.get_remote_sender_id():
			car.command = cmd.clamp(Vector4(-1, -1, 0, 0), Vector4.ONE)
			_silent[car.slot] = 0.0
			break


func recover() -> void:
	if hosting:
		race.recover(race.cars[seat])
	else:
		_recover.rpc_id(1, _epoch)


@rpc("any_peer", "call_remote", "reliable")
func _recover(epoch: int) -> void:
	if hosting and race and epoch == _epoch:
		for car in race.cars:
			if car.peer == multiplayer.get_remote_sender_id():
				race.recover(car)


# Race rules, positions and timing live only on the host. Clients send controls.
func _pack() -> PackedFloat32Array:
	var frame := PackedFloat32Array([race.tick, race.clock, race.grace])
	for c in race.cars:
		var flags := int(c.braking) | int(c.boosting) << 1 | int(c.drafting) << 2 | int(c.retired) << 3
		frame.append_array([c.distance, c.offset, c.speed, c.angle, c.steer, c.boost, c.drift,
			c.turbo, c.flash, c.impact, c.recovery, flags, c.next_gate, c.next_pad, c.lap_start,
			c.last_lap, c.best, c.finish, c.command.x, c.command.y])
	return frame


@rpc("authority", "call_remote", "unreliable_ordered", 2)
func _frame(epoch: int, data: PackedFloat32Array) -> void:
	_apply_frame(epoch, data, false)


@rpc("authority", "call_remote", "reliable")
func _final_frame(epoch: int, data: PackedFloat32Array) -> void:
	_apply_frame(epoch, data, true)


func _apply_frame(epoch: int, data: PackedFloat32Array, final: bool) -> void:
	if not race or epoch != _epoch or data.size() != 3 + race.cars.size() * SNAPSHOT_FIELDS:
		return
	if data[0] <= race.tick or race.complete:
		return
	loading = false
	snapshot_age = 0.0
	race.tick = int(data[0])
	race.clock = data[1]
	race.grace = data[2]
	race.complete = final
	var i := 3
	for c in race.cars:
		c.distance = data[i]
		c.offset = data[i + 1]
		c.speed = data[i + 2]
		c.angle = data[i + 3]
		c.steer = data[i + 4]
		c.boost = data[i + 5]
		c.drift = data[i + 6]
		c.turbo = data[i + 7]
		c.flash = data[i + 8]
		c.impact = data[i + 9]
		c.recovery = data[i + 10]
		var flags := int(data[i + 11])
		c.braking = (flags & 1) != 0
		c.boosting = (flags & 2) != 0
		c.drafting = (flags & 4) != 0
		c.retired = (flags & 8) != 0
		c.next_gate = int(data[i + 12])
		c.next_pad = int(data[i + 13])
		c.lap_start = data[i + 14]
		c.last_lap = data[i + 15]
		c.best = data[i + 16]
		c.finish = data[i + 17]
		c.command.x = data[i + 18]
		c.command.y = data[i + 19]
		i += SNAPSHOT_FIELDS
