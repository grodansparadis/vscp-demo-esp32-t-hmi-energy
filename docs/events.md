# The readings and VSCP events

## Where the data comes from

The electricity meter in the VSCP demo house has a P1/HAN port that sends the meter's readings every second. The [energy-p1 driver](https://github.com/grodansparadis/vscpl2drv-energy-p1) of the [VSCP daemon](https://docs.vscp.org) on Raspberry Pi 6 reads them and sends one VSCP event per reading. The daemon publishes the events on the [VSCP demo MQTT server](https://github.com/grodansparadis/vscp/wiki/VSCP-Demo-server):

```
mqtt.vscp.org, port 1883 (8883 with TLS), user vscp, password secret
```

The topic of an event is

```
vscp/{guid}/{class}/{type}/{sensor index}/{data byte 0}
```

and the payload is the event in JSON. You can watch them with mosquitto:

```bash
mosquitto_sub -h mqtt.vscp.org -u vscp -P secret -v -t 'vscp/25:00:00:00:00:00:00:00:00:00:00:00:08:0D:00:04/#'
```

```
vscp/25:00:00:00:00:00:00:00:00:00:00:00:08:0D:00:04/1040/14/4/4 {"measurement":{"sensorindex":4,"subzone":0,"unit":1,"value":5954.0,"zone":0},"vscpClass":1040,"vscpData":[4,0,0,1,53,57,53,52,46,48,48,48,48,48,48,0],"vscpDateTime":"2026-12-04T09:17:52Z","vscpGuid":"25:00:00:00:00:00:00:00:00:00:00:00:08:0D:00:04","vscpHead":32864,"vscpNote":"","vscpObId":0,"vscpTimeStamp":4294967295,"vscpType":14}
```

## The readings

The GUID of the driver is `25:00:00:00:00:00:00:00:00:00:00:00:08:0D:00:00`. The last byte of the GUID of each event is the reading (and also its sensor index), as described on the wiki page [VSCP Demo GUID's, Raspberry Pi 6](https://github.com/grodansparadis/vscp/wiki/VSCP-Demo-GUID%27s#raspberry-pi-6).

All readings are [CLASS2.MEASUREMENT_STR](https://grodansparadis.github.io/vscp-doc-spec/#/./class2.measurement_str) (1040) events.

| # | OBIS | Reading | VSCP type | Event unit | Shown as |
| :-: | :-: | --- | --- | :-: | :-: |
| 0 | 1-0:1.8.0 | Active energy out (total) | 13 Energy | kWh | kWh |
| 1 | 1-0:2.8.0 | Active energy in (total) | 13 Energy | kWh | kWh |
| 2 | 1-0:3.8.0 | Reactive energy out (total) | 65 Reactive energy | kvarh | kvarh |
| 3 | 1-0:4.8.0 | Reactive energy in (total) | 65 Reactive energy | kvarh | kvarh |
| 4 | 1-0:1.7.0 | Active power out | 14 Power | W | kW |
| 5 | 1-0:2.7.0 | Active power in | 14 Power | W | kW |
| 6 | 1-0:3.7.0 | Reactive power out | 64 Reactive power | kvar | kvar |
| 7 | 1-0:4.7.0 | Reactive power in | 64 Reactive power | kvar | kvar |
| 8 | 1-0:21.7.0 | Active power out L1 | 14 Power | W | kW |
| 9 | 1-0:41.7.0 | Active power out L2 | 14 Power | W | kW |
| 10 | 1-0:61.7.0 | Active power out L3 | 14 Power | W | kW |
| 11 | 1-0:22.7.0 | Active power in L1 | 14 Power | W | kW |
| 12 | 1-0:42.7.0 | Active power in L2 | 14 Power | W | kW |
| 13 | 1-0:62.7.0 | Active power in L3 | 14 Power | W | kW |
| 14 | 1-0:23.7.0 | Reactive power out L1 | 64 Reactive power | var | kvar |
| 15 | 1-0:43.7.0 | Reactive power out L2 | 64 Reactive power | var | kvar |
| 16 | 1-0:63.7.0 | Reactive power out L3 | 64 Reactive power | var | kvar |
| 17 | 1-0:24.7.0 | Reactive power in L1 | 64 Reactive power | var | kvar |
| 18 | 1-0:44.7.0 | Reactive power in L2 | 64 Reactive power | var | kvar |
| 19 | 1-0:64.7.0 | Reactive power in L3 | 64 Reactive power | var | kvar |
| 20 | 1-0:32.7.0 | Voltage L1 | 16 Electrical potential | V | V |
| 21 | 1-0:52.7.0 | Voltage L2 | 16 Electrical potential | V | V |
| 22 | 1-0:72.7.0 | Voltage L3 | 16 Electrical potential | V | V |
| 23 | 1-0:31.7.0 | Current L1 | 5 Electric current | A | A |
| 24 | 1-0:51.7.0 | Current L2 | 5 Electric current | A | A |
| 25 | 1-0:71.7.0 | Current L3 | 5 Electric current | A | A |

"Out" is from the grid to the house (used), "in" is from the house to the grid. The meter sends the total reactive power (6, 7) in kvar and the reactive power of each phase (14-19) in var.

The display finds the reading from the GUID, not from the class and type, so it does not depend on the type and unit in the event.

The same events can also come by [VSCP multicast, UDP or websocket](settings.md#event-source), from a VSCP daemon on your own network.

## How an event is read

An event is used if

- the class is 1040 (CLASS2.MEASUREMENT_STR) or 1060 (CLASS2.MEASUREMENT_FLOAT)
- the first 14 bytes of the GUID are the [GUID setting](settings.md), byte 15 is 0 and byte 16 is 0-25

Everything else is counted (the info page shows all events and the meter's) and ignored. From MQTT and ws2 the event is JSON; the value is taken from `measurement.value` if the event has it (as on the demo server). If not, it is decoded from the event data: for CLASS2.MEASUREMENT_STR the data is sensor index, zone, subzone, unit and the value as a string; for CLASS2.MEASUREMENT_FLOAT it is sensor index, zone, subzone, unit and the value as an 8-byte double, MSB first.

From multicast, UDP and ws1 the event has no `measurement` object, so the value is always decoded from the data. Both key styles of VSCP JSON are read, so this event works too:

```json
{"vscpclass":1040,"vscptype":5,"guid":"25:00:00:00:00:00:00:00:00:00:00:00:08:0D:00:17","data":[23,0,5,0,49,48,46,54,0]}
```

## Sending your own readings

Any program that publishes such events can feed the display. With mosquitto, this sets voltage L1 (reading 20) to 231.5 V:

```bash
mosquitto_pub -h mqtt.vscp.org -u vscp -P secret -t vscp/test \
  -m '{"vscpClass":1040,"vscpType":16,"vscpGuid":"25:00:00:00:00:00:00:00:00:00:00:00:08:0D:00:14","measurement":{"value":231.5}}'
```

On the demo server the real meter sends a new value a second later, so use your own broker (and [settings](settings.md)) to test this way.
