SET search_path = nf1;

CREATE INDEX devices_site_idx      ON devices (site_id);
CREATE INDEX readings_sensor_idx   ON readings (sensor_id, ts DESC);
CREATE INDEX readings_ts_idx       ON readings (ts);
CREATE INDEX readings_site_idx     ON readings (site_id);
CREATE INDEX alerts_device_idx     ON alerts (device_id, raised_at DESC);
