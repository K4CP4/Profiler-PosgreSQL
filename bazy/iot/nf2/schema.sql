-- Telemetria IoT, 2NF: region, model urządzenia i typ czujnika zapisane bezpośrednio w tabelach
-- lokalizacji, urządzeń i czujników.
DROP SCHEMA IF EXISTS nf2 CASCADE;
CREATE SCHEMA nf2;
SET search_path = nf2;

CREATE TABLE sites (
    site_id      integer PRIMARY KEY,
    region_name  text NOT NULL,
    timezone     text NOT NULL,
    country_code char(2) NOT NULL,
    name         text NOT NULL,
    latitude     double precision NOT NULL,
    longitude    double precision NOT NULL,
    installed_at timestamptz NOT NULL
);

CREATE TABLE devices (
    device_id       integer PRIMARY KEY,
    site_id         integer NOT NULL REFERENCES sites,
    vendor          text NOT NULL,
    model           text NOT NULL,
    firmware_family text NOT NULL,
    battery_mah     integer,
    serial          text NOT NULL UNIQUE,
    mac             macaddr NOT NULL,
    ip              inet NOT NULL,
    firmware        text NOT NULL,
    installed_at    timestamptz NOT NULL,
    last_seen       timestamptz NOT NULL,
    tags            text[] NOT NULL,
    config          jsonb NOT NULL
);

CREATE TABLE sensors (
    sensor_id    integer PRIMARY KEY,
    device_id    integer NOT NULL REFERENCES devices,
    type_name    text NOT NULL,
    unit         text NOT NULL,
    min_value    real NOT NULL,
    max_value    real NOT NULL,
    channel      smallint NOT NULL,
    calibration  jsonb NOT NULL,
    active       boolean NOT NULL
);

CREATE TABLE readings (
    reading_id   bigint PRIMARY KEY,
    sensor_id    integer NOT NULL REFERENCES sensors,
    ts           timestamptz NOT NULL,
    value        double precision NOT NULL,
    quality      smallint NOT NULL
);

CREATE TABLE alerts (
    alert_id     bigint PRIMARY KEY,
    sensor_id    integer NOT NULL REFERENCES sensors,
    raised_at    timestamptz NOT NULL,
    severity     smallint NOT NULL,
    message      text NOT NULL,
    acknowledged boolean NOT NULL
);
