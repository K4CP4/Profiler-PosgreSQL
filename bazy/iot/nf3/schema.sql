-- Telemetria IoT (czujniki), 3NF: regiony, modele urządzeń i typy czujników wydzielone.
-- Tabela pomiarów jest wąska (5 kolumn); typy: double precision, timestamptz, jsonb, inet, macaddr, text[].
DROP SCHEMA IF EXISTS nf3 CASCADE;
CREATE SCHEMA nf3;
SET search_path = nf3;

CREATE TABLE regions (
    region_id    smallint PRIMARY KEY,
    name         text NOT NULL UNIQUE,
    timezone     text NOT NULL,
    country_code char(2) NOT NULL
);

CREATE TABLE sites (
    site_id      integer PRIMARY KEY,
    region_id    smallint NOT NULL REFERENCES regions,
    name         text NOT NULL,
    latitude     double precision NOT NULL,
    longitude    double precision NOT NULL,
    installed_at timestamptz NOT NULL
);

CREATE TABLE device_models (
    model_id        smallint PRIMARY KEY,
    vendor          text NOT NULL,
    model           text NOT NULL,
    firmware_family text NOT NULL,
    battery_mah     integer
);

CREATE TABLE sensor_types (
    type_id      smallint PRIMARY KEY,
    name         text NOT NULL UNIQUE,
    unit         text NOT NULL,
    min_value    real NOT NULL,
    max_value    real NOT NULL
);

CREATE TABLE devices (
    device_id    integer PRIMARY KEY,
    site_id      integer NOT NULL REFERENCES sites,
    model_id     smallint NOT NULL REFERENCES device_models,
    serial       text NOT NULL UNIQUE,
    mac          macaddr NOT NULL,
    ip           inet NOT NULL,
    firmware     text NOT NULL,
    installed_at timestamptz NOT NULL,
    last_seen    timestamptz NOT NULL,
    tags         text[] NOT NULL,
    config       jsonb NOT NULL
);

CREATE TABLE sensors (
    sensor_id    integer PRIMARY KEY,
    device_id    integer NOT NULL REFERENCES devices,
    type_id      smallint NOT NULL REFERENCES sensor_types,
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
