"""Bounded, revision-checked controls over Cubean's existing /ws protocol."""
from __future__ import annotations
import asyncio
from .thermal import Thermal, calibration, calibration_check
from .forecast import live
from . import first_crack
from collections import OrderedDict, deque
from dataclasses import dataclass
from datetime import datetime, timezone
import ipaddress
import json
import math
import re
import secrets
import time
from typing import Any
import aiohttp
from . import __version__, arc_supervision as arc_ops, roastsense
from .firmware import supports_full, reported_version

EVENTS = {"CHARGE": "CHARGE", "DRY_END": "DRY", "FC_START": "FCs",
          "FC_END": "FCe", "SC_START": "SCs", "DROP": "DROP"}
NETWORKS = tuple(ipaddress.ip_network(n) for n in
                 ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16", "127.0.0.0/8"))


def validate_host(value: str) -> str:
    if not isinstance(value, str) or len(value) > 32:
        raise ValueError("Use the controller's private IPv4 address, optionally :port.")
    parts = value.strip().split(":")
    try:
        if len(parts) not in (1, 2):
            raise ValueError
        ip = ipaddress.IPv4Address(parts[0])
        port = int(parts[1]) if len(parts) == 2 else 80
        if not any(ip in network for network in NETWORKS) or not 1 <= port <= 65535:
            raise ValueError
    except ValueError:
        raise ValueError("Use a private LAN IPv4 address (not a URL), optionally :port.") from None
    return str(ip) if port == 80 else f"{ip}:{port}"


def utc() -> str:
    return datetime.now(timezone.utc).isoformat()


class BridgeError(Exception):
    def __init__(self, code: str, message: str, outcome: str = "not_sent"):
        super().__init__(message)
        self.code, self.outcome = code, outcome

    def result(self) -> dict:
        return {"ok": False, "code": self.code, "outcome": self.outcome,
                "message": str(self), "automatic_retry": False}


def integer(value: Any, minimum: int, maximum: int, name: str) -> int:
    if type(value) is not int or not minimum <= value <= maximum:
        raise BridgeError("invalid_input", f"{name} must be an integer from {minimum} to {maximum}.")
    return value


def number(value: Any, minimum: float, maximum: float, name: str) -> float:
    if type(value) not in (int, float) or not math.isfinite(value) or not minimum <= value <= maximum:
        raise BridgeError("invalid_input", f"{name} must be a finite number from {minimum} to {maximum}.")
    return float(value)


def boolean(value: Any) -> bool:
    if type(value) is not bool:
        raise BridgeError("invalid_input", "enabled must be true or false.")
    return value


def fingerprint(state: dict) -> tuple:
    # Ordinary milestones don't increment firmware controlRevision, so include them.
    return (state["session"], state["controlEpoch"], state["controlRevision"],
            state["running"], tuple(state["events"]), state.get("bootId"))


@dataclass
class Ticket:
    generation: int
    observed: float
    fingerprint: tuple
    used: bool = False


class Bridge:
    def __init__(self, host: str, *, timeout: float = 3.0, ticket_seconds: float = 30.0,
                 clock=time.monotonic, expected_identity: str | None = None):
        self.host = validate_host(host)
        self.expected_identity = expected_identity
        self.timeout, self.ticket_seconds, self.clock = timeout, ticket_seconds, clock
        self._lock = asyncio.Lock()
        self._session: aiohttp.ClientSession | None = None
        self._ws: aiohttp.ClientWebSocketResponse | None = None
        self._generation = 0
        self.thermal = Thermal()
        self._interrupt = 0
        self._tickets: OrderedDict[str, Ticket] = OrderedDict()
        self._history: list[list] = []
        self._optical: list[list] = []
        self._history_session: int | None = None
        self._actions: deque[dict] = deque(maxlen=100)
        self.version: str | None = None
        self.identity: str = expected_identity or host
        self.boot_id: str | None = None
        self.assist_detail: dict = {}
        self._assist_signature = None

    async def close(self):
        await self._disconnect()
        if self._session:
            await self._session.close()
            self._session = None

    async def _disconnect(self):
        self._generation += 1
        self._tickets.clear()
        self._history, self._history_session = [], None
        self._optical = []
        ws, self._ws = self._ws, None
        if ws:
            try:
                async with asyncio.timeout(1):
                    await ws.close()
            except (Exception, asyncio.CancelledError):
                pass

    def _client(self):
        return aiohttp.ClientSession(timeout=aiohttp.ClientTimeout(total=self.timeout),
                                     trust_env=False, raise_for_status=False)

    async def _identify(self, session: aiohttp.ClientSession) -> str:
        try:
            async with session.get(f"http://{self.host}/api/network", allow_redirects=False) as response:
                if response.status != 200:
                    raise ValueError("HTTP status")
                raw = bytearray()
                async for chunk in response.content.iter_chunked(4096):
                    raw.extend(chunk)
                    if len(raw) > 16384:
                        raise ValueError("Oversized identity")
                identity = json.loads(raw)
            version = identity.get("version", "")
            if self.expected_identity is not None and identity.get('ap') != self.expected_identity:
                raise BridgeError('wrong_controller', 'A different screen answered at the saved address. Select the correct screen in Cubean Connect; no control was sent.')
            if not supports_full(version):
                raise BridgeError("unsupported_firmware", f"The screen reports {reported_version(version)}. "
                                  "This companion requires Cubean VIEWE S31 Full 0.8.0 or a supported newer Full release. "
                                  "Check the installed firmware and selected screen address.")
            self.identity = str(identity.get("ap") or self.identity)[:64]
            if self.expected_identity is None and identity.get("ap"): self.expected_identity = self.identity
            return version
        except BridgeError:
            raise
        except (aiohttp.ClientError, TimeoutError, ValueError, TypeError, AttributeError) as exc:
            raise BridgeError("unavailable", "Cannot identify the configured controller. Check its IP, Wi-Fi and power; no control was sent.") from exc

    async def _connect(self):
        if self._ws and not self._ws.closed:
            return
        await self._disconnect()
        if self._session is None or self._session.closed:
            self._session = self._client()
        self.version = await self._identify(self._session)
        try:
            async with asyncio.timeout(self.timeout):
                self._ws = await self._session.ws_connect(
                    f"http://{self.host}/ws", max_msg_size=65536, autoping=True,
                    timeout=aiohttp.ClientWSTimeout(ws_close=1),
                    origin=f"http://{self.host}")
        except (aiohttp.ClientError, TimeoutError) as exc:
            raise BridgeError("unavailable", "Cannot reach the controller WebSocket. No control was sent.") from exc

    async def _request(self, ws, payload: dict, *, write: bool = False) -> dict:
        request = dict(payload, id=secrets.token_hex(12))
        try:
            async with asyncio.timeout(self.timeout):
                await ws.send_str(json.dumps(request, allow_nan=False, separators=(",", ":")))
                for _ in range(8):
                    message = await ws.receive()
                    if message.type != aiohttp.WSMsgType.TEXT:
                        raise ValueError("WebSocket closed or non-text reply")
                    result = json.loads(message.data, parse_constant=lambda x: (_ for _ in ()).throw(ValueError(x)))
                    if isinstance(result, dict) and result.get("id") == request["id"]:
                        return result
                raise ValueError("No matching reply")
        except (aiohttp.ClientError, TimeoutError, ValueError, TypeError, ConnectionError, RuntimeError) as exc:
            if write:
                raise BridgeError("outcome_unknown", "The control may have reached the controller, but its acknowledgement was lost. It was not resent. Read status and inspect the screen before another adjustment.", "unknown") from exc
            raise BridgeError("unavailable", "No valid live reply from the controller. Cached values are not live.") from exc

    def _validate_state(self, state: dict):
        try:
            if state.get("sharedControl") is not True:
                raise ValueError
            for key in ("session", "controlEpoch", "controlRevision"):
                integer(state[key], 0, 0xffffffff, key)
            for key in ("running", "fresh", "fault", "updating", "canControl", "pid"):
                if type(state[key]) is not bool:
                    raise ValueError
            if type(state["events"]) is not list or len(state["events"]) != 6:
                raise ValueError
            for event in state["events"]:
                integer(event, -1, 0xffffffff, "milestone")
            integer(state["elapsed"], 0, 0xffffffff, "elapsed")
            for key in ("Heat", "Fan", "Drum", "Cool"):
                number(state["data"][key], 0, 100, key)
            if state["fresh"]:
                number(state["data"]["BT"], -50, 400, "BT")
                if state["data"]["BT"] == -1:
                    raise ValueError
            if not isinstance(state.get("autoControl"), dict):
                raise ValueError
            integer(state["offset"], 0, 3601, "sample offset")
            if type(state["more"]) is not bool or type(state["samples"]) is not list or len(state["samples"]) > 240:
                raise ValueError
            for row in state["samples"]:
                if type(row) is not list or len(row) != 5:
                    raise ValueError
                integer(row[0], 0, 0xffffffff, "sample time")
                for v in row[1:]:
                    if v is not None and (type(v) not in (int, float) or not math.isfinite(v)):
                        raise ValueError
        except (KeyError, TypeError, ValueError, BridgeError) as exc:
            raise BridgeError("invalid_telemetry", "The controller response is incomplete or incompatible. No control was sent.") from exc

    async def _read(self) -> dict:
        await self._connect()
        try:
            state = await self._request(self._ws, {"command": "getData", "session": self._history_session if self._history_session is not None else -1, "since": len(self._history)})
            self._validate_state(state)
            if state.get('bootId') and state['bootId'] != self.boot_id:
                if self.boot_id is not None:
                    state = await self._request(self._ws, {"command":"getData", "session":-1, "since":0})
                    self._validate_state(state)
                    self._history=[];self._history_session=None
                self.boot_id = state['bootId']
                self._tickets.clear()
                self._assist_signature = None
                self.assist_detail = {}
            if state["session"] != self._history_session or state["offset"] == 0:
                self._history = []
                self._optical = []
                self._history_session = state["session"]
            if state["offset"] != len(self._history) or len(self._history) + len(state["samples"]) > 3601:
                raise BridgeError("invalid_telemetry", "Roast sample sequence changed. Read status again.")
            auxiliary = state.get("roastSense")
            if isinstance(auxiliary, dict):
                try:
                    page = roastsense.aligned(auxiliary.get("rows", []), state["samples"])
                    if page and self._optical and page[0][0] <= self._optical[-1][0]:
                        raise ValueError("Duplicate optical history")
                    self._optical.extend(page)
                except ValueError:
                    # Bad optical data must not interfere with the BT/control path.
                    state['roastSense'] = {'state': 'invalid'}
            self._history.extend(state["samples"])
            try:
                self.thermal.observe(state, time.monotonic(), self._generation)
            except (KeyError, TypeError, ValueError, AttributeError, ArithmeticError):
                self.thermal = Thermal()
            return state
        except (BridgeError, asyncio.CancelledError):
            await self._disconnect()
            raise

    def _snapshot(self, state: dict, *, issue_ticket: bool = True) -> dict:
        key = None
        if issue_ticket:
            key = secrets.token_urlsafe(24)
            self._tickets[key] = Ticket(self._generation, self.clock(), fingerprint(state))
            while len(self._tickets) > 64:
                self._tickets.popitem(last=False)
        data = state["data"]
        ror = data.get("RoR")
        if type(ror) not in (int, float) or not math.isfinite(ror):
            ror = None
        arc_summary = arc_ops.live(state, self.version)
        assist = state.get("assist")
        if isinstance(assist, dict) and isinstance(assist.get("arc"), dict) and arc_summary.get("forecast_source") == "unavailable":
            raw = dict(assist["arc"])
            raw.update(bt15=None, bt30=None, bt60=None, ror30=None, target30=None,
                       modelForecast=False, optimizing=False, dh=None, df=None)
            assist = dict(assist, arc=raw)
        return {"ok": True, "connected": True, "observed_at": utc(), "firmware": self.version,
                "bean_drop": {"online": state.get("doorOnline"), "operator_checked": state.get("doorChecked"),
                              "check_needed": state.get("doorCheckNeeded"),
                              "command_only": {12:"lock",13:"unlock"}.get(state.get("doorOutput"), "unknown")},
                "connect_version": __version__, "arc_status": arc_summary,
                "forecast": live(state, self._history_session, self._history),
                "thermal_dynamics": self.thermal.report(), "temperature_units": "C", "bt_c": data["BT"] if state["fresh"] else None,
                "ror_c_per_min": ror if state["fresh"] else None,
                "fresh": state["fresh"], "running": state["running"], "elapsed_seconds": state.get("elapsed"),
                "outputs": {"heat_percent": data["Heat"], "fan_percent": data["Fan"],
                            "drum_on": data["Drum"] > 0, "cooling_on": data["Cool"] > 0},
                "outputs_are_settings_not_measured_feedback": True,
                "fault": state["fault"], "updating": state["updating"], "can_control": state["canControl"],
                "blocked_reason": str(state.get("controlBlock", ""))[:512],
                "owner": str(state.get("owner", ""))[:64], "pid": state["pid"],
                "automatic_control": state["autoControl"],
                "roast_sense": roastsense.live(state),
                "first_crack": first_crack.live(state),
                "assist": assist, "batch": state.get("batch"),
                "calibration_check": calibration_check(assist, state.get("notice"), state_packet=state, firmware=self.version),
                "controller_id": self.identity, "boot_id": state.get("bootId"),
                "events_seconds": dict(zip(EVENTS, state["events"])),
                "notice_device_data": str(state.get("notice", ""))[:512],
                "session": state["session"], "control_epoch": state["controlEpoch"],
                "control_revision": state["controlRevision"],
                "state_key": key, "state_key_valid_seconds": self.ticket_seconds,
                "state_key_use": "One adjustment only. Read status again after a rejection, timeout, reconnect or screen/web edit."}

    async def thermal_dynamics(self) -> dict:
        async with self._lock:
            state = await self._read()
            detail = await self._profile_detail(state) if isinstance(state.get("assist"), dict) else {}
            return {"ok": True, "observed_at": utc(), "firmware": self.version,
                    "fresh": state["fresh"], "fault": state["fault"],
                    "thermal_dynamics": self.thermal.report(trace=True),
                    "calibration": calibration(detail, state_packet=state, firmware=self.version)}

    async def forecast(self):
        async with self._lock:
            state = await self._read()
            return {"ok": True, "forecast": live(state, self._history_session, self._history)}

    async def status(self) -> dict:
        async with self._lock:
            return self._snapshot(await self._read())

    async def _profile_detail(self, state):
        """Lock held by caller. Reject a plan edited between the two reads."""
        if (state.get("assist") or {}).get("schema") != 1:
            return {}
        reply = await self._request(self._ws, {"command": "assist", "op": "get"})
        if (reply.get('ok') is not True or reply.get('epoch') != state['controlEpoch']
                or reply.get('revision') != state['controlRevision'] or not isinstance(reply.get('assist'), dict)):
            raise BridgeError("controls_changed", "The profile read could not be matched to live controls. Read again.")
        return reply['assist']

    async def guidance_context(self):
        async with self._lock:
            state = await self._read()
            detail = await self._profile_detail(state)
            return self._snapshot(state, issue_ticket=False), detail.get('profile')

    async def review_arc(self, mode: str) -> dict:
        async with self._lock:
            state = await self._read()
            detail = await self._profile_detail(state) if arc_ops.supported(state, self.version) else {}
            return arc_ops.review(state, detail, mode, self.version, self.identity)

    async def arc_command(self, operation: str, expected_state: str, *, mode=None, review_id=None,
                          model_id=None, roast_id=None, store=None, reviewed=False, supervised=False):
        """Three narrowly typed operations. Never accept model JSON or raw commands from MCP."""
        if operation not in ('arcLoad', 'arcStart', 'arcUnload'):
            raise BridgeError('invalid_input', 'Unsupported ARC action.')
        interrupt = self._interrupt
        sent = False
        operation_id = secrets.token_hex(16)
        action = {'operation_id': operation_id, 'mode': mode, 'model_id': model_id}
        try:
            self._ticket(expected_state)
            if operation in ('arcLoad','arcStart') and reviewed is not True:
                raise BridgeError('review_required', 'The operator must review the selected model or profile.')
            if operation == 'arcStart' and (supervised is not True or mode not in arc_ops.MODES):
                raise BridgeError('supervision_required', 'An explicit supervised heat or hybrid start is required.')
            if operation == 'arcLoad':
                model, version = await asyncio.to_thread(arc_ops.local_model, store, roast_id, model_id)
            async with self._lock:
                ticket = self._ticket(expected_state)
                state = await self._read()
                self._ticket(expected_state)
                if ticket.fingerprint != fingerprint(state) or interrupt != self._interrupt:
                    raise BridgeError('controls_changed', 'Check the current roast and controls again.')
                blockers = arc_ops.interlocks(state, self.version, self.identity)
                if blockers:
                    raise BridgeError('arc_blocked', ' '.join(blockers))
                x = state['assist']['arc']
                payload = dict(command='assist', op=operation, operationId=operation_id,
                               epoch=state['controlEpoch'], revision=state['controlRevision'])
                if operation == 'arcLoad':
                    arc_ops.check_load(state, model, version, self.version, self.identity)
                    payload['model'] = model
                elif operation == 'arcUnload':
                    if x.get('mode') != 'observe' or x.get('loaded') is not True or x.get('modelId') != model_id:
                        raise BridgeError('arc_blocked', 'Unload only the selected model with ARC in Observer.')
                else:
                    detail = await self._profile_detail(state)
                    check = arc_ops.review(state, detail, mode, self.version, self.identity)
                    if not check['ready']:
                        raise BridgeError('arc_blocked', ' '.join(check['blockers']))
                    if review_id != check['review_id']:
                        raise BridgeError('review_changed', 'Review this exact roast, model, profile and mode again.')
                    model_id = x['modelId']
                    action['model_id'] = model_id
                    payload.update(modelId=model_id, mode=mode, reviewed=True, supervised=True)
                # Review may have yielded to a STOP, timeout or disconnect.
                self._ticket(expected_state)
                if interrupt != self._interrupt:
                    raise BridgeError('controls_changed', 'Controls interrupted. Inspect the screen.')
                ticket.used = True
                sent = True
                try:
                    reply = await self._request(self._ws, payload, write=True)
                    if reply.get('ok') is False:
                        raise BridgeError('controller_rejected', str(reply.get('error','Rejected'))[:512], 'rejected')
                    a = reply.get('assist')
                    ack = a.get('arc') if isinstance(a, dict) else None
                    if (reply.get('ok') is not True or not isinstance(ack, dict)
                            or a.get('lastOperation') != operation_id or a.get('lastOutcome') != 'applied'
                            or reply.get('epoch') != state['controlEpoch']
                            or reply.get('revision') != (state['controlRevision'] + 1) % (2 ** 32)
                            or ack.get('loaded') is not (operation != 'arcUnload')
                            or (operation != 'arcUnload' and ack.get('modelId') != model_id)
                            or ack.get('mode') != (mode if operation == 'arcStart' else 'observe')
                            or (operation == 'arcStart' and a.get('profileState') != 'running')):
                        raise BridgeError('outcome_unknown', 'Unverified ARC reply. Inspect the S31. No retry was made.', 'unknown')
                except (BridgeError, asyncio.CancelledError):
                    await self._disconnect()
                    raise
                self._audit(operation, action, 'accepted')
                try:
                    after = self._snapshot(await self._read())
                except BridgeError:
                    after = None
                return {'ok': True, 'outcome': 'accepted', 'action': operation, 'operation_id': operation_id,
                        'acknowledged_mode': ack['mode'], 'acknowledged_model': ack.get('modelId'),
                        'readback_available': after is not None, 'state': after, 'automatic_retry': False,
                        'message': ('S31 accepted the profile. Supervise at the machine. Disconnecting does not stop it.'
                                    if operation == 'arcStart' else 'Model memory updated. This command does not change outputs.')}
        except (KeyError, TypeError, ValueError) as exc:
            self._audit(operation, action, 'unknown' if sent else 'not_sent', 'invalid_data')
            if sent:
                raise BridgeError('outcome_unknown', 'Inspect the screen before any further adjustment.', 'unknown') from exc
            raise BridgeError('arc_blocked', str(exc)[:512]) from exc
        except BridgeError as exc:
            self._audit(operation, action, exc.outcome, exc.code)
            raise
        except asyncio.CancelledError:
            self._audit(operation, action, 'unknown' if sent else 'not_sent', 'cancelled')
            raise

    async def recent_data(self, samples: int = 120) -> dict:
        integer(samples, 1, 900, "samples")
        async with self._lock:
            state = await self._read()
            session = state["session"]
            generation = self._generation
            # The firmware graph is at most 3,601 samples / 16 bounded pages.
            for _ in range(15):
                if not state["more"]:
                    break
                before = len(self._history)
                state = await self._read()
                if self._generation != generation or state["session"] != session or len(self._history) <= before:
                    raise BridgeError("history_changed", "The roast changed while fetching samples. Read the history again.")
            if state["more"]:
                raise BridgeError("history_incomplete", "The firmware graph exceeded the bounded history request.")
            recent = self._history[-samples:]
            start = recent[0][0] if recent else None
            return {"ok": True, "session": session, "columns": ["elapsed_seconds", "bt_c", "ror_c_per_min", "heat_percent", "fan_percent"],
                    "samples": recent, "total_available": len(self._history),
                    "roast_sense": roastsense.packet([r for r in self._optical if start is not None and r[0] >= start]),
                    "source": "Current or last roast graph held by the firmware; historical samples are not live readings.",
                    "fresh_now": state["fresh"], "recording_now": state["running"]}

    def _ticket(self, key: str) -> Ticket:
        if not isinstance(key, str) or len(key) > 100:
            raise BridgeError("stale_state", "Read get_roast_status before adjusting controls.")
        ticket = self._tickets.get(key)
        if not ticket or ticket.used or ticket.generation != self._generation or self.clock() - ticket.observed > self.ticket_seconds:
            raise BridgeError("stale_state", "The state key expired, was used, or belongs to an old connection. Read get_roast_status and review current values.")
        return ticket

    def _payload(self, action: str, value: Any) -> dict:
        if action in ("setHeat", "setFan"):
            integer(value, 0, 100, "percent")
        elif action in ("setDrum", "setCool", "automatic"):
            boolean(value)
            if action != "automatic":
                value = 100 if value else 0
        elif action == "preheat":
            value = number(value, 80, 220, "target_c")
        elif action == "setTarget":
            value = number(value, 1, 220, "target_c")
        elif action == "mark":
            if not isinstance(value, str) or value not in EVENTS:
                raise BridgeError("invalid_input", "Choose a supported roast milestone.")
            return {"command": "mark", "event": EVENTS[value]}
        else:
            raise BridgeError("invalid_input", "This command is not exposed by MCP.")
        return {"command": action, "value": value}

    def _audit(self, action: str, value: Any, outcome: str, detail: str = ""):
        self._actions.append({"time": utc(), "action": action, "value": value,
                              "outcome": outcome, "detail": detail[:256]})

    def recent_actions(self, limit: int = 20) -> dict:
        integer(limit, 1, 100, "limit")
        return {"ok": True, "actions": list(self._actions)[-limit:],
                "scope": "This MCP process only; memory history clears on restart. Firmware diagnostics capture accepted web controls separately."}

    async def adjust(self, action: str, value: Any, expected_state: str) -> dict:
        payload = self._payload(action, value)
        interrupt = self._interrupt
        async with self._lock:
            ticket = self._ticket(expected_state)
            try:
                state = await self._read()
                # _read may reconnect; the old ticket must never survive that.
                self._ticket(expected_state)
                if interrupt != self._interrupt or ticket.fingerprint != fingerprint(state):
                    raise BridgeError("controls_changed", "The screen, web app, roast session or emergency stop changed since the last status. Read status again; the adjustment was not sent.")
                if not state["canControl"]:
                    raise BridgeError("control_blocked", str(state.get("controlBlock", "Controller currently blocks adjustments."))[:512])
                ticket.used = True
                payload.update(epoch=state["controlEpoch"], revision=state["controlRevision"])
                # Consume the key before send: a repeated MCP call cannot replay a write.
                try:
                    reply = await self._request(self._ws, payload, write=True)
                except (BridgeError, asyncio.CancelledError):
                    await self._disconnect()
                    raise
                if reply.get("ok") is not True:
                    if reply.get("ok") is False:
                        raise BridgeError("controller_rejected", str(reply.get("error", "Controller rejected the adjustment."))[:512], "rejected")
                    await self._disconnect()
                    raise BridgeError("outcome_unknown", "Invalid control acknowledgement. No retry was made; inspect the controller and read status.", "unknown")
                self._audit(action, value, "accepted")
                try:
                    after = self._snapshot(await self._read())
                except BridgeError:
                    after = None
                return {"ok": True, "outcome": "accepted", "action": action, "value": value,
                        "state": after, "readback_available": after is not None,
                        "message": "Firmware accepted the command. Output settings are not physical feedback.",
                        "automatic_retry": False}
            except BridgeError as exc:
                self._audit(action, value, exc.outcome, exc.code)
                raise
            except asyncio.CancelledError:
                # A cancelled write can have applied even though its caller vanished.
                self._audit(action, value, "unknown" if ticket.used else "not_sent", "call_cancelled")
                raise

    async def emergency(self, command: str = "stop") -> dict:
        if command not in ("stop", "cancelPreheat"):
            raise BridgeError("invalid_input", "Unknown emergency action.")
        # A separate bounded connection lets STOP bypass an in-flight telemetry read.
        # Revision checking prevents an older ordinary write arriving after STOP.
        self._interrupt += 1
        self._tickets.clear()
        sent = False
        try:
            async with self._client() as session:
                version = await self._identify(session)
                async with asyncio.timeout(self.timeout):
                    ws = await session.ws_connect(f"http://{self.host}/ws", max_msg_size=65536,
                            timeout=aiohttp.ClientWSTimeout(ws_close=1), origin=f"http://{self.host}")
                sent = True
                reply = await self._request(ws, {"command": command}, write=True)
                if reply.get("ok") is not True:
                    if reply.get("ok") is False:
                        raise BridgeError("controller_rejected", str(reply.get("error", "Stop was rejected."))[:512], "rejected")
                    raise BridgeError("outcome_unknown", "Stop acknowledgement was invalid. Check the screen immediately.", "unknown")
                self._audit(command, None, "accepted")
                return {"ok": True, "outcome": "accepted", "firmware": version,
                        "action": command, "automatic_retry": False,
                        "message": "Firmware accepted STOP + COOL." if command == "stop" else "Firmware accepted heat OFF; fan and drum settings are retained.",
                        "recording_note": "This does not mark DROP. Use the DROP milestone to finish recording."}
        except BridgeError as exc:
            self._audit(command, None, exc.outcome, exc.code)
            raise
        except (aiohttp.ClientError, TimeoutError) as exc:
            outcome = "unknown" if sent else "not_sent"
            self._audit(command, None, outcome, "stop_connection_failed")
            raise BridgeError("outcome_unknown" if sent else "unavailable", "Could not confirm the stop. Use the touchscreen or roaster's physical controls immediately; no command was resent.", outcome) from exc

    async def assist_read(self, operation: str = "get", offset: int = 0) -> dict:
        if operation not in ("get", "calibrationData"):
            raise BridgeError("invalid_input", "Unknown read operation")
        integer(offset, 0, 1801, "offset")
        async with self._lock:
            state = await self._read()
            if state.get("assist", {}).get("schema") != 1:
                raise BridgeError("unsupported_firmware", "Roast Assist requires VIEWE Full 0.9.0 or newer.")
            reply = await self._request(self._ws, {"command": "assist", "op": operation, "offset": offset})
            if reply.get("ok") is not True:
                raise BridgeError("controller_rejected", str(reply.get("error", "Assist read failed")))
            return reply

    async def assist_adjust(self, operation: str, data: dict, expected_state: str) -> dict:
        from .models import Profile, CalibrationPlan, Preset
        from pydantic import ValidationError
        allowed = {"profileStage", "profileStart", "profilePause", "profileResume", "calibrationStart", "calibrationSave", "presetSave", "presetApply", "presetRollback", "batch"}
        if operation not in allowed or not isinstance(data, dict):
            raise BridgeError("invalid_input", "Unsupported assist operation")
        try:
            if operation == "profileStage":
                payload = {"profile": Profile.model_validate(data["profile"]).model_dump()}
            elif operation == "calibrationStart":
                if data.get("emptyDrumConfirmed") is not True or data.get("supervised") is not True:
                    raise ValueError("Confirm empty drum and supervision of the reviewed plan")
                payload = {"plan": CalibrationPlan.model_validate(data["plan"]).model_dump(), "emptyDrumConfirmed": True, "supervised": True}
            elif operation == "presetSave":
                payload = {"preset": Preset.model_validate(data["preset"]).model_dump()}
            elif operation == "presetApply":
                payload = {"index": integer(data["index"], 0, 7, "index")}
            elif operation == "batch":
                payload = {"beans": data["beans"], "notes": data["notes"], "weight": number(data["weight"], 0, 5000, "weight")}
                if any(not isinstance(payload[k], str) or len(payload[k].encode())>n or any(ord(c)<32 for c in payload[k]) for k,n in [("beans",63),("notes",127)]):
                    raise ValueError("Invalid batch text")
            else:
                if data: raise ValueError("This operation has no data fields")
                payload = {}
        except (ValidationError, ValueError, KeyError, TypeError) as exc:
            raise BridgeError("invalid_input", str(exc)[:1024]) from exc
        operation_id = secrets.token_hex(16)
        interrupt = self._interrupt
        async with self._lock:
            ticket = self._ticket(expected_state)
            state = await self._read()
            self._ticket(expected_state)
            if state.get("assist", {}).get("schema") != 1:
                raise BridgeError("unsupported_firmware", "Roast Assist requires VIEWE Full 0.9.0 or newer")
            if interrupt != self._interrupt or ticket.fingerprint != fingerprint(state):
                raise BridgeError("controls_changed", "Controls changed. Read status and review again; no operation was sent.")
            ticket.used = True
            payload.update(command="assist", op=operation, operationId=operation_id, epoch=state["controlEpoch"], revision=state["controlRevision"])
            try:
                reply = await self._request(self._ws, payload, write=True)
                if reply.get("ok") is not True:
                    if reply.get("ok") is False: raise BridgeError("controller_rejected", str(reply.get("error", "Rejected"))[:512], "rejected")
                    raise BridgeError("outcome_unknown", "Unrecognized acknowledgement; inspect status, do not repeat automatically.", "unknown")
                self.assist_detail = reply.get("assist", {})
                self._audit(operation, operation_id, "accepted")
                return {"ok": True, "outcome": "accepted", "operation_id": operation_id, "automatic_retry": False, "assist": reply.get("assist"), "message": "Accepted by firmware; read status for progress and persistence result."}
            except (BridgeError, asyncio.CancelledError):
                await self._disconnect()
                raise

    async def observe(self) -> dict:
        """One read-only observation. Backfill at most one page per iteration."""
        async with self._lock:
            state = await self._read()
            a = state.get("assist", {})
            signature = (state.get("bootId"), state["session"], a.get("profileId"), a.get("profileRevision"), a.get("runId"), a.get("calibrationState"), state.get("controlRevision"))
            if a.get("schema") == 1 and signature != self._assist_signature:
                reply = await self._request(self._ws, {"command": "assist", "op": "get"})
                if reply.get("ok") is True:
                    self.assist_detail = reply.get("assist", {})
                    self._assist_signature = signature
            return {"state": state, "details": self.assist_detail, "rows": list(self._history), "optical": list(self._optical), "controller": self.identity, "firmware": self.version}
