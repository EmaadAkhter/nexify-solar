//! Nexify domain: the wire format the dock speaks, the events that flow over
//! NATS, device authentication, and the pure loss-attribution maths.
//! No I/O lives here, so everything is unit-tested on the host.

pub mod account;
pub mod alert;
pub mod auth;
pub mod firmware;
pub mod loss;
pub mod model;
pub mod subjects;
pub mod time;

pub use model::*;
