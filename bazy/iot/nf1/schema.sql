-- Telemetria IoT, 1NF: brak tabel słownikowych. Pomiar (readings) i alarm (alerts) zawierają
-- komplet danych czujnika, urządzenia, lokalizacji i regionu; urządzenia również są płaskie.
DROP SCHEMA IF EXISTS nf1 CASCADE;
CREATE SCHEMA nf1;
SET search_path = nf1;

CREATE TABLE devices (
    device_id       integer PRIMARY KEY,
    serial          text NOT NULL UNIQUE,
    mac             macaddr NOT NULL,
    ip              inet NOT NULL,
    firmware        text NOT NULL,
    installed_at    timestamptz NOT NULL,
    last_seen       timestamptz NOT NULL,
    tags            text[] NOT NULL,
    config          jsonb NOT NULL,
    vendor          text NOT NULL,
    model           text NOT NULL,
    firmware_family text NOT NULL,
    site_id         integer NOT NULL,
    site_name       text NOT NULL,
    region_name     text NOT NULL,
    timezone        text NOT NULL,
    latitude        double precision NOT NULL,
    longitude       double precision NOT NULL
);

CREATE TABLE readings (
    reading_id      bigint PRIMARY KEY,
    ts              timestamptz NOT NULL,
    value           double precision NOT NULL,
    quality         smallint NOT NULL,
    sensor_id       integer NOT NULL,
    sensor_channel  smallint NOT NULL,
    sensor_active   boolean NOT NULL,
    type_name       text NOT NULL,
    unit            text NOT NULL,
    device_id       integer NOT NULL,
    device_serial   text NOT NULL,
    vendor          text NOT NULL,
    model           text NOT NULL,
    firmware        text NOT NULL,
    site_id         integer NOT NULL,
    site_name       text NOT NULL,
    region_name     text NOT NULL,
    timezone        text NOT NULL
);

CREATE TABLE alerts (
    alert_id        bigint PRIMARY KEY,
    raised_at       timestamptz NOT NULL,
    severity        smallint NOT NULL,
    message         text NOT NULL,
    acknowledged    boolean NOT NULL,
    sensor_id       integer NOT NULL,
    type_name       text NOT NULL,
    unit            text NOT NULL,
    device_id       integer NOT NULL,
    vendor          text NOT NULL,
    model           text NOT NULL,
    site_id         integer NOT NULL,
    site_name       text NOT NULL,
    region_name     text NOT NULL
);
