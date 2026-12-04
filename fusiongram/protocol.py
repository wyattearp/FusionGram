"""Yaesu FTM-300D MH-85A11U USB Host protocol implementation."""
from __future__ import annotations

import threading
import time
from dataclasses import asdict, dataclass, field
from typing import Protocol

from fusiongram.potato import validate_baseline_jpeg

YAESU_VID = 0x26AA
FTM300D_PID = 0x0000
VERIFIED_CLASS = 0xFF
VERIFIED_SUBCLASS = 0x01
EP_BULK_OUT = 0x02
EP_INT_IN = 0x81
BULK_CHUNK_SIZE = 64

REQ_START_JPEG = 0xD1
REQ_END_JPEG = 0xD2
REQ_TX_TRIGGER = 0xD3
REQ_GET_QUALITY = 0xD4


@dataclass(frozen=True)
class DeviceDescriptorInfo:
    vid: int
    pid: int
    bcd_device: int
    dev_class: int
    dev_subclass: int
    dev_protocol: int
    endpoints: tuple[str, ...] = field(default_factory=tuple)

    def is_verified_ftm300d(self) -> bool:
        return (
            self.vid == YAESU_VID
            and self.pid == FTM300D_PID
            and self.dev_class == VERIFIED_CLASS
            and self.dev_subclass == VERIFIED_SUBCLASS
        )

    def summary(self) -> str:
        eps = ", ".join(self.endpoints) if self.endpoints else "none"
        return (
            f"VID=0x{self.vid:04X} PID=0x{self.pid:04X} bcd=0x{self.bcd_device:04X} "
            f"class={self.dev_class:02X}/{self.dev_subclass:02X}/{self.dev_protocol:02X} "
            f"eps=[{eps}]"
        )

    def to_dict(self) -> dict:
        d = asdict(self)
        d["summary"] = self.summary()
        return d


@dataclass(frozen=True)
class RadioStatus:
    connected: bool
    state: str = "disconnected"  # "verified" | "unverified" | "disconnected"
    bypassed: bool = False
    quality: int | None = None
    resolution: int | None = None
    device: DeviceDescriptorInfo | None = None
    error: str | None = None


class UsbTransport(Protocol):
    """Minimal USB Host transport abstraction (PyUSB on Pi, Mock in tests)."""

    def inspect_device(self) -> DeviceDescriptorInfo | None: ...
    def open_and_reset(self) -> None: ...
    def close(self) -> None: ...
    def ctrl_in(self, b_request: int, w_value: int, w_index: int, length: int) -> bytes: ...
    def ctrl_out(self, b_request: int, w_value: int, w_index: int) -> None: ...
    def int_in(self, length: int, timeout_ms: int) -> bytes: ...
    def bulk_out(self, data: bytes, timeout_ms: int) -> int: ...


class PyUSBTransport:
    """Real USB Host transport using pyusb for Yaesu USB devices (VID=0x26AA)."""

    def __init__(self, vid: int = YAESU_VID) -> None:
        self.vid = vid
        self._dev = None

    def _find_yaesu(self):
        import usb.core
        return usb.core.find(idVendor=self.vid)

    def inspect_device(self) -> DeviceDescriptorInfo | None:
        dev = self._find_yaesu()
        info = None
        if dev is not None:
            eps: list[str] = []
            try:
                cfg = dev[0]
                for intf in cfg:
                    for ep in intf:
                        eps.append(f"0x{ep.bEndpointAddress:02X}(attr={ep.bmAttributes},max={ep.wMaxPacketSize})")
            except Exception:
                pass
            info = DeviceDescriptorInfo(
                vid=int(dev.idVendor),
                pid=int(dev.idProduct),
                bcd_device=int(dev.bcdDevice),
                dev_class=int(dev.bDeviceClass),
                dev_subclass=int(dev.bDeviceSubClass),
                dev_protocol=int(dev.bDeviceProtocol),
                endpoints=tuple(eps),
            )
        return info

    def open_and_reset(self) -> None:
        import usb.util

        dev = self._find_yaesu()
        if dev is None:
            raise RuntimeError(f"Yaesu USB device (VID={self.vid:#06x}) not connected")
        # Bus reset triggers DVST -> usb0_reset_pipes() (SQCLR) on RX64M,
        # preventing DATA0/DATA1 toggle desync on EP2 OUT.
        dev.reset()
        dev.set_configuration()
        usb.util.claim_interface(dev, 0)
        self._dev = dev

    def close(self) -> None:
        if self._dev is not None:
            import usb.util
            try:
                usb.util.release_interface(self._dev, 0)
                usb.util.dispose_resources(self._dev)
            finally:
                self._dev = None

    def ctrl_in(self, b_request: int, w_value: int, w_index: int, length: int) -> bytes:
        return bytes(self._dev.ctrl_transfer(0xC0, b_request, w_value, w_index, length, timeout=1000))

    def ctrl_out(self, b_request: int, w_value: int, w_index: int) -> None:
        self._dev.ctrl_transfer(0x40, b_request, w_value, w_index, None, timeout=1000)

    def int_in(self, length: int, timeout_ms: int) -> bytes:
        return bytes(self._dev.read(EP_INT_IN, length, timeout=timeout_ms))

    def bulk_out(self, data: bytes, timeout_ms: int) -> int:
        return int(self._dev.write(EP_BULK_OUT, data, timeout=timeout_ms))


class MockUsbTransport:
    """In-memory mock FTM-300D transport for local UI testing (--mock)."""

    def __init__(self, mode: str = "verified", quality: int = 90, resolution: int = 0) -> None:
        self.mode = mode  # "verified" | "unverified" | "disconnected"
        self.quality = quality
        self.resolution = resolution
        self.last_jpeg: bytes = b""
        self._buf = bytearray()

    def inspect_device(self) -> DeviceDescriptorInfo | None:
        if self.mode == "disconnected":
            return None
        pid = FTM300D_PID if self.mode == "verified" else 0x0042
        return DeviceDescriptorInfo(
            vid=YAESU_VID,
            pid=pid,
            bcd_device=0x0100,
            dev_class=VERIFIED_CLASS,
            dev_subclass=VERIFIED_SUBCLASS,
            dev_protocol=0x00,
            endpoints=("0x02(attr=2,max=64)", "0x81(attr=3,max=64)"),
        )

    def open_and_reset(self) -> None:
        if self.mode == "disconnected":
            raise RuntimeError("Mock radio disconnected")
        self._buf.clear()

    def close(self) -> None:
        pass

    def ctrl_in(self, b_request: int, w_value: int, w_index: int, length: int) -> bytes:
        return bytes([self.quality])[:length]

    def ctrl_out(self, b_request: int, w_value: int, w_index: int) -> None:
        if b_request == REQ_END_JPEG:
            self.last_jpeg = bytes(self._buf)
            print(f"[MOCK FTM-300D] 0xD2 transfer complete ({len(self.last_jpeg)} B)")
        elif b_request == REQ_TX_TRIGGER:
            print(f"[MOCK FTM-300D] 0xD3 TX trigger -> {w_value}")

    def int_in(self, length: int, timeout_ms: int) -> bytes:
        return bytes([0x01, self.resolution, self.quality])

    def bulk_out(self, data: bytes, timeout_ms: int) -> int:
        self._buf.extend(data)
        return len(data)


class FTM300DClient:
    """Thread-safe MH-85A11U protocol client with unverified-device safety gate."""

    def __init__(self, transport: UsbTransport | None = None) -> None:
        self._transport = transport if transport is not None else PyUSBTransport()
        self._lock = threading.Lock()
        self._bypass_unverified = False

    def set_bypass(self, enabled: bool) -> None:
        with self._lock:
            self._bypass_unverified = bool(enabled)

    def _require_allowed_unlocked(self) -> DeviceDescriptorInfo:
        info = self._transport.inspect_device()
        if info is None:
            self._bypass_unverified = False
            raise RuntimeError("No Yaesu USB device connected")
        if not info.is_verified_ftm300d() and not self._bypass_unverified:
            raise PermissionError(f"Unverified USB device ({info.summary()}) — enable bypass to proceed")
        return info

    def probe(self) -> RadioStatus:
        status = RadioStatus(connected=False, state="disconnected")
        with self._lock:
            info = self._transport.inspect_device()
            if info is None:
                self._bypass_unverified = False
                status = RadioStatus(connected=False, state="disconnected", error="No Yaesu USB device found")
            elif not info.is_verified_ftm300d() and not self._bypass_unverified:
                status = RadioStatus(
                    connected=True,
                    state="unverified",
                    bypassed=False,
                    device=info,
                    error=f"Unverified USB device: {info.summary()}",
                )
            else:
                state = "verified" if info.is_verified_ftm300d() else "unverified"
                try:
                    self._transport.open_and_reset()
                    q_bytes = self._transport.ctrl_in(REQ_GET_QUALITY, 0, 0, 1)
                    rpt = self._transport.int_in(64, timeout_ms=1000)
                    qual = q_bytes[0] if q_bytes else (rpt[2] if len(rpt) >= 3 else None)
                    res = rpt[1] if len(rpt) >= 2 else None
                    status = RadioStatus(
                        connected=True,
                        state=state,
                        bypassed=(state == "unverified" and self._bypass_unverified),
                        quality=qual,
                        resolution=res,
                        device=info,
                    )
                except Exception as exc:
                    status = RadioStatus(
                        connected=False,
                        state=state,
                        bypassed=self._bypass_unverified,
                        device=info,
                        error=str(exc),
                    )
                finally:
                    self._transport.close()
        return status

    def _stream_jpeg_unlocked(self, jpeg: bytes) -> int:
        n = len(jpeg)
        self._transport.ctrl_out(REQ_START_JPEG, n & 0xFFFF, (n >> 16) & 0xFF)
        sent = 0
        for off in range(0, n, BULK_CHUNK_SIZE):
            sent += self._transport.bulk_out(jpeg[off:off + BULK_CHUNK_SIZE], timeout_ms=2000)
        self._transport.ctrl_out(REQ_END_JPEG, 0, 0)
        return sent

    def _pulse_tx_unlocked(self, hold_s: float) -> None:
        self._transport.ctrl_out(REQ_TX_TRIGGER, 1, 0)
        time.sleep(hold_s)
        self._transport.ctrl_out(REQ_TX_TRIGGER, 0, 0)

    def preview_jpeg(self, jpeg: bytes) -> int:
        """Upload baseline JPEG to FTM-300D (displays Save/Send preview on screen)."""
        validate_baseline_jpeg(jpeg)
        with self._lock:
            self._require_allowed_unlocked()
            try:
                self._transport.open_and_reset()
                sent = self._stream_jpeg_unlocked(jpeg)
            finally:
                self._transport.close()
        return sent

    def trigger_tx(self, hold_s: float = 0.3) -> None:
        """Pulse 0xD3(1)->0xD3(0) to trigger C4FM RF transmit of the staged photo."""
        with self._lock:
            self._require_allowed_unlocked()
            try:
                self._transport.open_and_reset()
                self._pulse_tx_unlocked(hold_s)
            finally:
                self._transport.close()

    def send_and_tx(self, jpeg: bytes, settle_s: float = 3.5, hold_s: float = 0.3) -> int:
        """Upload JPEG, wait for radio preview/save, and trigger C4FM TX in one USB session."""
        validate_baseline_jpeg(jpeg)
        with self._lock:
            self._require_allowed_unlocked()
            try:
                self._transport.open_and_reset()
                sent = self._stream_jpeg_unlocked(jpeg)
                time.sleep(settle_s)
                self._pulse_tx_unlocked(hold_s)
            finally:
                self._transport.close()
        return sent
