SET search_path = nf2;

CREATE UNIQUE INDEX customers_email_idx ON customers (email);
CREATE INDEX customers_country_idx    ON customers (country);
CREATE INDEX products_category_idx    ON products (category);
CREATE INDEX orders_customer_idx      ON orders (customer_id);
CREATE INDEX orders_date_idx          ON orders (order_date);
CREATE INDEX order_items_product_idx  ON order_items (product_id);
