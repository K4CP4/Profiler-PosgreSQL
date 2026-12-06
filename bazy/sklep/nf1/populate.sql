-- Wariant 1NF wypełniany z danych 3NF (schemat nf3): jedna pozycja zamówienia = jeden wiersz.
SET search_path = nf1;

INSERT INTO sales
SELECT o.order_id, oi.line_no, o.order_date, st.name,
       c.customer_id, c.first_name, c.last_name, c.email, co.name, ci.name, c.street, c.registered_at,
       p.product_id, p.name, cat.name, s.name, p.stock,
       oi.quantity, oi.unit_price
FROM nf3.order_items oi
JOIN nf3.orders o ON o.order_id = oi.order_id
JOIN nf3.order_statuses st ON st.status_id = o.status_id
JOIN nf3.customers c ON c.customer_id = o.customer_id
JOIN nf3.cities ci ON ci.city_id = c.city_id
JOIN nf3.countries co ON co.country_id = ci.country_id
JOIN nf3.products p ON p.product_id = oi.product_id
JOIN nf3.categories cat ON cat.category_id = p.category_id
JOIN nf3.suppliers s ON s.supplier_id = p.supplier_id;
