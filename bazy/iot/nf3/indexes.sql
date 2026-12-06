SET search_path = nf3;

CREATE INDEX sites_region_idx      ON sites (region_id);
CREATE INDEX devices_site_idx      ON devices (site_id);
CREATE INDEX devices_model_idx     ON devices (model_id);
CREATE INDEX sensors_device_idx    ON sensors (device_id);
CREATE INDEX sensors_type_idx      ON sensors (type_id);
CREATE INDEX readings_sensor_idx   ON readings (sensor_id, ts DESC);
CREATE INDEX readings_ts_idx       ON readings (ts);
CREATE INDEX alerts_sensor_idx     ON alerts (sensor_id, raised_at DESC);
