"""Temporary LAN download endpoint and Windows GATT peripheral. No file serving."""
from gatt_round import RoundTrip
import argparse
from contextlib import AsyncExitStack
from session_id import session_uuid
import asyncio
import ipaddress
import re
import time
import uuid
from winrt.windows.devices.bluetooth.genericattributeprofile import (
    GattServiceProvider, GattServiceProviderAdvertisingParameters,
    GattLocalCharacteristicParameters, GattCharacteristicProperties as Props,
    GattProtectionLevel)
from winrt.windows.storage.streams import DataWriter

parser = argparse.ArgumentParser()
parser.add_argument("address", type=lambda value: None if value == "ble" else ipaddress.IPv4Address(value),
                    help="LAN IPv4 address, or ble for GATT only")
parser.add_argument("session", help="session UUID or eight digits for foreground BLE")
parser.add_argument("--seconds", type=int, default=600)
args = parser.parse_args()
if args.address and len(args.session)==8:
    parser.error("HTTP sessions require a full UUID")
try:
    args.session = session_uuid(args.session)
except ValueError:
    parser.error("Use a UUID or an eight-digit BLE code")
if (args.address and not args.address.is_private) or not 1 <= args.seconds <= 1800:
    parser.error("Use the LAN address and a bounded test duration")
network = ipaddress.ip_network(f"{args.address}/24", strict=False) if args.address else None
start = time.monotonic()
chunk = bytes(range(256)) * 256
size = 8 * 1024 * 1024
transfer = RoundTrip()


def log(*items):
    print(f"{time.monotonic()-start:.3f}", *items, flush=True)


async def client(reader, writer):
    peer = writer.get_extra_info("peername")[0]
    try:
        if ipaddress.ip_address(peer) not in network:
            return
        head = await asyncio.wait_for(reader.readuntil(b"\r\n\r\n"), 4)
        method, path, _ = head.split(b"\r\n", 1)[0].decode("ascii").split()
        prefix = f"/{args.session}/"
        if method != "GET" or not path.startswith(prefix):
            return
        cmd = path[len(prefix):]
        if not re.fullmatch(r"(?:data|status)/[0-9-]{1,96}", cmd):
            return
        length = size if cmd.startswith("data/") else 0
        writer.write(f"HTTP/1.1 200 OK\r\nContent-Length: {length}\r\nConnection: close\r\nCache-Control: no-store\r\n\r\n".encode())
        for _ in range(length // len(chunk)):
            writer.write(chunk)
            await asyncio.wait_for(writer.drain(), 5)
        await writer.drain()
        log(peer, cmd, length, "gatt", transfer.writes, transfer.bad)
    except (ValueError, ConnectionError, asyncio.IncompleteReadError, asyncio.LimitOverrunError, TimeoutError):
        log(peer, "incomplete")
    finally:
        writer.close()


def encode(data):
    buf = DataWriter()
    if data:
        buf.write_bytes(data)
    return buf.detach_buffer()


async def receive(event, deferred, reading):
    try:
        request = await event.get_request_async()
        if request is None:
            transfer.bad += 1
            return
        if reading:
            transfer.read(request, encode)
        else:
            before = transfer.writes
            transfer.write(request)
            if transfer.writes != before and (before == 0 or transfer.writes % 100 == 0):
                log("BLE verified", transfer.writes, "reads", transfer.completed_reads)
    except Exception as exc:
        transfer.bad += 1
        log("BLE error", repr(exc))
    finally:
        deferred.complete()


async def main():
    loop = asyncio.get_running_loop()
    provider = (await GattServiceProvider.create_async(args.session)).service_provider
    params = GattLocalCharacteristicParameters()
    params.characteristic_properties = Props.READ | Props.WRITE
    params.read_protection_level = params.write_protection_level = GattProtectionLevel.PLAIN
    result = await provider.service.create_characteristic_async(uuid.UUID(int=args.session.int ^ 1), params)
    char = result.characteristic
    if not char:
        raise RuntimeError(result.error)

    def handler(reading):
        def incoming(_, event):
            asyncio.run_coroutine_threadsafe(receive(event, event.get_deferral(), reading), loop)
        return incoming

    read_token = char.add_read_requested(handler(True))
    token = char.add_write_requested(handler(False))
    advertising = GattServiceProviderAdvertisingParameters()
    advertising.is_connectable = advertising.is_discoverable = True
    try:
        provider.start_advertising_with_parameters(advertising)
        async with AsyncExitStack() as stack:
            if args.address:
                server = await asyncio.start_server(client, str(args.address), 48761, limit=4096)
                await stack.enter_async_context(server)
            for tick in range(args.seconds):
                await asyncio.sleep(1)
                if tick % 20 == 0:
                    log("HTTP ready; BLE" if args.address else "BLE only", provider.advertisement_status.name, transfer.writes, transfer.bad)
    finally:
        provider.stop_advertising()
        char.remove_read_requested(read_token)
        char.remove_write_requested(token)
        log("BLE reads served", transfer.completed_reads)
        log("stopped", transfer.writes, transfer.bad)


asyncio.run(main())
if not transfer.verified_bytes:
    raise SystemExit("BLE transfer not verified")
log("BLE verified payload bytes", transfer.verified_bytes)
if args.address:
    log("Check tablet download and concurrent progress with the matching report")
