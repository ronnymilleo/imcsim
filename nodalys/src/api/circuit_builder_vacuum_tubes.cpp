/**
 * @file    circuit_builder_vacuum_tubes.cpp
 * @brief   Vacuum tube device builder methods of CircuitBuilder.
 */

#include "nodalys/circuit_builder.h"

#include "api/circuit_builder_impl.h"
#include "compiler/circuit_description.h"
#include <utility>

namespace Nodalys {

/**
 * @brief   Adds a four-terminal Norman Koren vacuum tube pentode / beam tetrode with inter-electrode capacitances.
 * @details Terminal currents are reported as `name.P`, `name.G1`, `name.G2` and `name.K`, summing the core device and
 *          its capacitors on each terminal.
 * @param[in] name          Element designator.
 * @param[in] plate         Plate (anode) node.
 * @param[in] control_grid  Control grid (G1) node.
 * @param[in] screen_grid   Screen grid (G2) node.
 * @param[in] cathode       Cathode (K) node.
 * @param[in] params        Norman Koren pentode model parameters.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddPentode(std::string name,
                                           const NodeId plate,
                                           const NodeId control_grid,
                                           const NodeId screen_grid,
                                           const NodeId cathode,
                                           const PentodeParameters &params) {
    m_Impl->Description.TrackNodes({plate, control_grid, screen_grid, cathode});
    m_Impl->Description.Elements.push_back(PentodeSpec{
        .Name = std::move(name),
        .Plate = plate,
        .ControlGrid = control_grid,
        .ScreenGrid = screen_grid,
        .Cathode = cathode,
        .Params = params,
    });
    return *this;
}

/**
 * @brief   Adds a three-terminal Norman Koren vacuum tube triode with inter-electrode capacitances.
 * @details Terminal currents are reported as `name.P`, `name.G` and `name.K`, summing the core device and its
 *          capacitors on each terminal.
 * @param[in] name     Element designator.
 * @param[in] plate    Plate (anode) node.
 * @param[in] grid     Control grid node.
 * @param[in] cathode  Cathode node.
 * @param[in] params   Norman Koren triode model parameters.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddTriode(std::string name,
                                          const NodeId plate,
                                          const NodeId grid,
                                          const NodeId cathode,
                                          const TriodeParameters &params) {
    m_Impl->Description.TrackNodes({plate, grid, cathode});
    m_Impl->Description.Elements.push_back(TriodeSpec{
        .Name = std::move(name),
        .Plate = plate,
        .Grid = grid,
        .Cathode = cathode,
        .Params = params,
    });
    return *this;
}

} // namespace Nodalys
