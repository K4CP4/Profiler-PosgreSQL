-- Wariant 2NF wypełniany z danych 3NF (schemat nf3).
SET search_path = nf2;

INSERT INTO customers
SELECT c.customer_id, c.first_name, c.last_name, c.email, co.name, ci.name, c.street, c.registered_at
FROM nf3.customers c
JOIN nf3.cities ci ON ci.city_id = c.city_id
JOIN nf3.countries co ON co.country_id = ci.country_id;

INSERT INTO products
SELECT p.product_id, cat.name, s.name, p.name, p.unit_price, p.stock
FROM nf3.products p
JOIN nf3.categories cat ON cat.category_id = p.category_id
JOIN nf3.suppliers s ON s.supplier_id = p.supplier_id;

INSERT INTO orders
SELECT o.order_id, o.customer_id, st.name, o.order_date
FROM nf3.orders o
JOIN nf3.order_statuses st ON st.status_id = o.status_id;

INSERT INTO order_items SELECT * FROM nf3.order_items;
