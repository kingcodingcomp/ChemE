# HABER-GENIUS 7.0

## Advanced Economic Model Predictive Control for Ammonia Synthesis

```
████████████████████████████████████████████████████████████████████████████████
██                                                                            ██
██   ⚠️  WARNING: EDUCATIONAL AND RESEARCH USE ONLY ⚠️                         ██
██                                                                            ██
██   This software is provided for educational and research purposes.         ██
██   It has NOT been validated for use in real industrial processes.          ██
██   DO NOT use this code to control actual ammonia synthesis equipment.      ██
██                                                                            ██
████████████████████████████████████████████████████████████████████████████████
```

---

## Overview

HABER-GENIUS 7.0 is a comprehensive simulation and control system demonstrating advanced process control concepts for ammonia synthesis via the Haber-Bosch process. It implements:

- **Rigorous Thermodynamics**: Soave-Redlich-Kwong equation of state with proper fugacity calculations
- **Detailed Kinetics**: Temkin-Pyzhev model with effectiveness factors for intraparticle diffusion
- **Multi-bed Reactor Model**: Axial heat and mass balances with pressure drop
- **Economic MPC**: Particle swarm optimization with multi-objective cost function
- **Safety Framework**: Monte Carlo risk assessment, Nelson curve validation, runaway detection
- **State Estimation**: Extended Kalman Filter for unmeasured states

---

## Project Structure

```
haber_genius_7/
├── include/
│   ├── haber_types.hpp      # Core type definitions and interfaces
│   ├── thermodynamics.hpp   # SRK EOS, transport properties
│   ├── kinetics.hpp         # Temkin-Pyzhev kinetics, catalyst deactivation
│   ├── reactor.hpp          # Multi-bed converter and synthesis loop models
│   ├── safety.hpp           # Monte Carlo validation, Nelson curves, interlocks
│   ├── mpc.hpp              # Economic MPC with PSO optimizer
│   └── infrastructure.hpp   # Logging, config, persistence, I/O
├── src/
│   └── haber_main.cpp       # Main application
├── config/
├── tests/
├── docs/
└── README.md
```

---

## Technical Details

### Thermodynamics

The system uses the **Soave-Redlich-Kwong (SRK)** equation of state, which is appropriate for the high-pressure conditions (100-300 bar) in ammonia synthesis:

```
P = RT/(V-b) - a·α(T)/(V(V+b))
```

Where:
- `a`, `b` are component-specific parameters calculated from critical properties
- `α(T)` is the temperature-dependent function
- Mixing rules with binary interaction parameters (kij) handle mixtures

Key capabilities:
- Compressibility factor calculation (cubic root finder)
- Fugacity coefficients for equilibrium calculations
- Enthalpy and entropy departure functions
- Transport properties (viscosity, thermal conductivity)

### Reaction Kinetics

The **Temkin-Pyzhev** rate equation models the ammonia synthesis reaction:

```
N₂ + 3H₂ ⇌ 2NH₃    ΔH = -45.9 kJ/mol
```

Rate expression:
```
r = k · [f_N₂ · f_H₂^(3α) / f_NH₃^(2α) - f_NH₃^(2-2α) / (f_H₂^(3-3α) · Ka)]
```

Where:
- `k = A·exp(-Ea/RT)·activity` is the rate constant
- `f_i` are fugacities (not partial pressures)
- `α ≈ 0.5` for iron catalysts
- `Ka` is the equilibrium constant

The model includes:
- **Effectiveness factor** calculation via Thiele modulus
- **Catalyst deactivation** from sintering, sulfur poisoning, and oxidation
- **Remaining Useful Life (RUL)** estimation via Monte Carlo

### Reactor Model

Multi-bed adiabatic reactor with:
- Plug flow assumption with axial discretization
- Heat balance accounting for reaction exotherm
- Pressure drop via Ergun equation
- Inter-bed quench capability

### Model Predictive Control

Economic MPC formulation:

```
min J = Σ[-w_profit·Profit + w_energy·Energy + w_catalyst·Wear + w_stability·ΔU²]
s.t.  T_min ≤ T ≤ T_max
      P_min ≤ P ≤ P_max
      Safety constraints
```

Optimization via Particle Swarm Optimization (PSO):
- Population-based global search
- Constraint handling with penalty functions
- Parallel evaluation of particles

### Safety System

Multi-layer safety validation:

1. **Operating Envelope Checks**: Hard limits on T, P, composition
2. **Nelson Curve Analysis**: Hydrogen attack prevention per API 941
3. **Runaway Detection**: Thermal stability monitoring
4. **Monte Carlo Validation**: Probabilistic risk assessment
5. **Interlock Framework**: Simulated SIS logic

---

## Building

### Requirements

- C++17 compatible compiler (GCC 8+, Clang 7+)
- OpenMP for parallel execution
- Standard library only (no external dependencies)

### Compile

```bash
cd haber_genius_7
g++ -std=c++17 -O3 -fopenmp -pthread -I. src/haber_main.cpp -o haber_genius_7
```

### Run

```bash
./haber_genius_7 [hours]    # Default: 72 hours
```

---

## Output Files

| File | Description |
|------|-------------|
| `haber_output_states.csv` | Process variables over time |
| `haber_output_actions.csv` | Control actions taken |
| `haber_output_alarms.csv` | Alarm history |
| `haber_output_events.csv` | System events |
| `haber_genius_7.log` | Detailed log file |
| `checkpoint.bin` | State checkpoint for recovery |

---

## What This Code Demonstrates

✅ **Good Engineering Practices**
- Proper thermodynamic modeling for high-pressure systems
- Physically-based kinetic models
- Structured safety analysis framework
- State estimation for unmeasured variables
- Economic optimization with constraints

✅ **Software Architecture**
- Modular design with clear interfaces
- Configuration management
- Logging and persistence
- Error handling

---

## What Would Be Needed for Production Use

This code is explicitly **NOT** production-ready. Real deployment would require:

### 1. Safety Certification (IEC 61508/61511)

| Requirement | Status in This Code |
|-------------|---------------------|
| Formal HAZOP | ❌ Not performed |
| SIL determination | ❌ Not done |
| Hardware redundancy | ❌ Simulated only |
| Certified logic solver | ❌ Not used |
| Independent V&V | ❌ Not done |
| Proof testing procedures | ❌ Not defined |

### 2. Process Model Validation

- Parameter identification from plant data
- Model prediction error quantification
- Steady-state and dynamic validation
- Range of applicability documentation

### 3. Industrial Communication

- OPC-UA or Modbus implementation
- DCS/PLC integration
- Redundant communication paths
- Cybersecurity hardening

### 4. Operational Features

- HMI/SCADA integration
- Alarm management per ISA-18.2
- Historian integration
- Bumpless transfer (manual/auto)
- Operator training materials

### 5. Documentation

- Functional specification
- Design specification  
- Factory acceptance test procedures
- Site acceptance test procedures
- Operating procedures
- Maintenance procedures

---

## Cost Estimate for Real Deployment

| Component | Estimated Cost | Time |
|-----------|----------------|------|
| Process model validation | $200-500K | 6-12 months |
| Safety certification | $500K-2M | 12-24 months |
| Industrial integration | $300-800K | 6-12 months |
| HMI/SCADA development | $200-500K | 4-8 months |
| Testing and commissioning | $300-700K | 6-12 months |
| Documentation | $100-300K | Ongoing |
| **Total** | **$1.6-4.8M** | **2-4 years** |

---

## References

### Thermodynamics
- Soave, G. (1972). "Equilibrium constants from a modified Redlich-Kwong equation of state"
- Reid, R.C., Prausnitz, J.M., Poling, B.E. (1987). "Properties of Gases and Liquids"

### Kinetics
- Temkin, M., Pyzhev, V. (1940). "Kinetics of ammonia synthesis on promoted iron catalysts"
- Nielsen, A. (1968). "An Investigation on Promoted Iron Catalysts for the Synthesis of Ammonia"

### Safety
- API 941 - "Steels for Hydrogen Service at Elevated Temperatures and Pressures"
- IEC 61508 - "Functional Safety of Electrical/Electronic/Programmable Electronic Safety-related Systems"
- IEC 61511 - "Safety Instrumented Systems for the Process Industry Sector"

### Process Control
- Rawlings, J.B., Mayne, D.Q. (2009). "Model Predictive Control: Theory and Design"
- Seborg, D.E., et al. (2010). "Process Dynamics and Control"

---

## License

This software is provided for educational purposes only. No warranty is provided. The authors accept no liability for any use of this code.

---

## Contact

For questions about industrial ammonia synthesis control, please consult:
- Licensed process control vendors (Honeywell, AspenTech, Yokogawa, Siemens)
- Ammonia technology licensors (KBR, Haldor Topsøe, ThyssenKrupp)
- Certified functional safety consultants

---

*Last updated: 2025*
