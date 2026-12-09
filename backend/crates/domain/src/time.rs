use chrono::{DateTime, Datelike, NaiveDate, Utc};

pub const BUCKET_S: i64 = 900;

pub fn dt(ts: i64) -> DateTime<Utc> {
    DateTime::from_timestamp(ts, 0).unwrap_or_default()
}
/// UTC day partition for a unix time.
pub fn day(ts: i64) -> NaiveDate {
    dt(ts).date_naive()
}
/// "YYYY-MM" month partition.
pub fn month(ts: i64) -> String {
    let d = dt(ts);
    format!("{:04}-{:02}", d.year(), d.month())
}
/// Start of the 15-minute loss-river bucket.
pub fn bucket(ts: i64) -> i64 {
    ts.div_euclid(BUCKET_S) * BUCKET_S
}
pub fn hour(ts: i64) -> i64 {
    ts.div_euclid(3600) * 3600
}
pub fn now() -> i64 {
    Utc::now().timestamp()
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn partitions() {
        let t = 1_765_260_123; // 2025-12-09 05:55:23 UTC
        assert_eq!(bucket(t), 1_765_260_000);
        assert_eq!(bucket(1_765_260_900), 1_765_260_900);
        assert_eq!(month(t), "2025-12");
        assert_eq!(day(t).to_string(), "2025-12-09");
        assert_eq!(hour(t) % 3600, 0);
    }
}
