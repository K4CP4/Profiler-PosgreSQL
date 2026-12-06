-- Zapytania scenariuszy obciążenia dla wariantu 'nf3' (3NF).
-- Format: "-- name: <nazwa>" rozpoczyna zapytanie; parametry pozycyjne $1, $2, ...

-- name: join_read
-- Szczegóły zamówienia wraz z pozycjami ($1 = order_id).
SELECT o.order_id, o.order_date, st.name AS status, c.first_name, c.last_name,
       oi.line_no, p.name AS product, cat.name AS category, oi.quantity, oi.unit_price
FROM orders o
JOIN order_statuses st ON st.status_id = o.status_id
JOIN customers c ON c.customer_id = o.customer_id
JOIN order_items oi ON oi.order_id = o.order_id
JOIN products p ON p.product_id = oi.product_id
JOIN categories cat ON cat.category_id = p.category_id
WHERE o.order_id = $1::bigint
ORDER BY oi.line_no;

-- name: analytical
-- Przychód wg kategorii i kraju w 90-dniowym oknie czasowym ($1 = początek okna).
SELECT cat.name AS category, co.name AS country,
       count(DISTINCT o.order_id) AS orders, sum(oi.quantity * oi.unit_price) AS revenue
FROM orders o
JOIN order_items oi ON oi.order_id = o.order_id
JOIN products p ON p.product_id = oi.product_id
JOIN categories cat ON cat.category_id = p.category_id
JOIN customers c ON c.customer_id = o.customer_id
JOIN cities ci ON ci.city_id = c.city_id
JOIN countries co ON co.country_id = ci.country_id
WHERE o.order_date >= $1::timestamp AND o.order_date < $1::timestamp + interval '90 days'
GROUP BY cat.name, co.name
ORDER BY revenue DESC
LIMIT 20;

-- name: analytical_monthly
-- Miesięczny przychód dla jednej kategorii ($1 = nazwa kategorii).
SELECT date_trunc('month', o.order_date) AS month,
       count(DISTINCT o.order_id) AS orders, sum(oi.quantity * oi.unit_price) AS revenue
FROM order_items oi
JOIN orders o ON o.order_id = oi.order_id
JOIN products p ON p.product_id = oi.product_id
JOIN categories cat ON cat.category_id = p.category_id
WHERE cat.name = $1::text
GROUP BY 1
ORDER BY 1;

-- name: analytical_top_customers
-- Dziesięciu klientów z największymi wydatkami w kraju w ciągu roku ($1 = kraj, $2 = początek okna).
SELECT c.customer_id, c.last_name, sum(oi.quantity * oi.unit_price) AS spent
FROM orders o
JOIN order_items oi ON oi.order_id = o.order_id
JOIN customers c ON c.customer_id = o.customer_id
JOIN cities ci ON ci.city_id = c.city_id
JOIN countries co ON co.country_id = ci.country_id
WHERE co.name = $1::text
  AND o.order_date >= $2::timestamp AND o.order_date < $2::timestamp + interval '365 days'
GROUP BY c.customer_id, c.last_name
ORDER BY spent DESC
LIMIT 10;

-- name: insert_order
-- Nowe zamówienie ($1 = order_id, $2 = customer_id).
INSERT INTO orders (order_id, customer_id, status_id, order_date)
VALUES ($1::bigint, $2::int, 1, localtimestamp);

-- name: insert_line
-- Pozycja zamówienia z ceną katalogową ($1 = order_id, $2 = line_no, $3 = product_id, $4 = ilość).
INSERT INTO order_items (order_id, line_no, product_id, quantity, unit_price)
SELECT $1::bigint, $2::smallint, p.product_id, $4::int, p.unit_price
FROM products p
WHERE p.product_id = $3::int;

-- name: update_stock
-- Zmniejszenie stanu magazynowego ($1 = product_id, $2 = ilość).
UPDATE products SET stock = stock - $2::int WHERE product_id = $1::int;

-- name: check
-- Odcisk zawartości (identyczny we wszystkich wariantach): liczba pozycji, przychód i skrót danych.
SELECT count(*) AS lines, sum(oi.quantity * oi.unit_price) AS revenue,
       md5(string_agg(oi.order_id || ':' || oi.line_no || ':' || c.email || ':' || cat.name || ':' || co.name,
                      ',' ORDER BY oi.order_id, oi.line_no)) AS digest
FROM order_items oi
JOIN orders o ON o.order_id = oi.order_id
JOIN customers c ON c.customer_id = o.customer_id
JOIN cities ci ON ci.city_id = c.city_id
JOIN countries co ON co.country_id = ci.country_id
JOIN products p ON p.product_id = oi.product_id
JOIN categories cat ON cat.category_id = p.category_id;

-- name: cleanup
-- Usuwa zamówienia utworzone przez obciążenie.
DELETE FROM order_items WHERE order_id >= {generated_base};
DELETE FROM orders WHERE order_id >= {generated_base};
