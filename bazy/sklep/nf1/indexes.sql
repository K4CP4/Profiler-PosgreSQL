SET search_path = nf1;

CREATE INDEX sales_customer_idx       ON sales (customer_id);
CREATE INDEX sales_email_idx          ON sales (customer_email);
CREATE INDEX sales_product_idx        ON sales (product_id);
CREATE INDEX sales_category_idx       ON sales (product_category);
CREATE INDEX sales_date_idx           ON sales (order_date);
CREATE INDEX sales_country_idx        ON sales (customer_country);
