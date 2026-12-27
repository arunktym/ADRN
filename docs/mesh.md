# Mesh: MeshCore companion

ADRN speaks the MeshCore protocol over the board's SX1262 radio and behaves
like a companion node: it sends and receives for its user and never repeats
packets for others. It works alongside MeshCore repeaters, room servers and
the MeshCore phone app on the same radio preset.

## Identity

On first start the node makes an Ed25519 key pair and keeps it in flash
(NVS namespace `meshcore`). The first four bytes of the public key are the
node id shown in the app, and the first byte is the path hash used in
routing. The node name defaults to `ADRN <id>` and can be changed in Mesh >
Settings. Settings backup includes the identity, so a restored device keeps
its id and contacts.

## Adverts

An advert carries the public key, a timestamp, the name, node type and
optionally the GPS position, signed with the private key. Receiving a valid
advert creates or updates a contact; adverts with a bad signature or an old
timestamp are dropped. "Scan for nodes" and "Announce myself" send adverts;
automatic adverts every N hours are optional. Zero-hop adverts reach direct
neighbours only; flood adverts are repeated by every repeater in range.

## Messages

- **Direct messages** use a shared secret derived from both nodes' keys
  (X25519), AES-128 encryption and an HMAC. The receiver acknowledges, so
  the sender shows "delivered". The first message floods; once a path is
  learned, later messages go directly along it.
- **Channels** use a shared key. The Public channel is built in; other
  channels are added with the key the group shares, in base64 (16 or 32
  bytes).

Messages are stored on the card under `/adrn` and survive restarts. Unread
counts show on the Mesh page; a toast appears for messages arriving while
another app is open.

## Radio presets

Chosen under Mesh > Settings or Network > LoRa. Every preset follows a MeshCore regional
setting: frequency, bandwidth, spreading factor, coding rate and power. The
default is "Sydney, NSW" (Mid: 915.075 MHz, SF9, 125 kHz), which Greater Sydney
and most of NSW use; pick "Victoria" (Narrow) south of the border. Two nodes on different
presets cannot hear each other at all, so check the local community's page
(nswmesh.au, meshsydney.com) when travelling. This hardware is
the 915 MHz variant; presets for other bands are not offered because the
radio front end would not work with them.

## Web access

`/api/mesh` lists threads or returns a thread's messages as JSON;
`/api/mesh/send` posts a message. The browser's Mesh section uses the same.

## Testing hooks

Over serial, `A` sends a flood advert, `P` sends "hello" on the Public
channel and `M <hex>` injects a raw packet as if the radio had received it.
The log prints every packet (`[mc] rx ...`) with type, hops and SNR.
