SET search_path = nf3;

CREATE INDEX cities_country_idx       ON cities (country_id);
CREATE UNIQUE INDEX customers_email_idx ON customers (email);
CREATE INDEX customers_city_idx       ON customers (city_id);
CREATE INDEX products_category_idx    ON products (category_id);
CREATE INDEX products_supplier_idx    ON products (supplier_id);
CREATE INDEX orders_customer_idx      ON orders (customer_id);
CREATE INDEX orders_date_idx          ON orders (order_date);
CREATE INDEX order_items_product_idx  ON order_items (product_id);
