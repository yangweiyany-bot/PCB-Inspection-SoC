module stage_06_result_report_top (
    output wire [3:0] boot_led_n, input wire key_n,
    input wire clk,
    input wire rst_n,
    input wire uart_rx,
    output wire uart_tx,
    output wire [11:0] sdram_addr,
    output wire [1:0] sdram_ba,
    output wire sdram_cas_n,
    output wire sdram_cke,
    output wire sdram_cs_n,
    inout wire [15:0] sdram_dq,
    output wire [1:0] sdram_dqm,
    output wire sdram_ras_n,
    output wire sdram_we_n,
    output wire sdram_clk
);
    wire [4:0] pll_clocks;
    wire pll_locked;
    wire system_reset_n = rst_n & pll_locked;
    wire [1:0] controller_dqm;
    reg powerup_mask;

    // Both clocks are 50MHz. The +7.5ns SDRAM phase is constrained in SDC.
    altpll pll (
        .inclk({1'b0, clk}),
        .areset(~rst_n),
        .clk(pll_clocks),
        .locked(pll_locked),
        .pllena(1'b1),
        .pfdena(1'b1),
        .clkena(6'b111111),
        .extclkena(4'b1111)
    );
    defparam pll.inclk0_input_frequency = 20000,
             pll.intended_device_family = "Cyclone IV E",
             pll.operation_mode = "NORMAL",
             pll.compensate_clock = "CLK0",
             pll.bandwidth_type = "AUTO",
             pll.clk0_divide_by = 1,
             pll.clk0_multiply_by = 1,
             pll.clk0_duty_cycle = 50,
             pll.clk0_phase_shift = "0",
             pll.clk1_divide_by = 1,
             pll.clk1_multiply_by = 1,
             pll.clk1_duty_cycle = 50,
             pll.clk1_phase_shift = "7500",
             pll.port_areset = "PORT_USED",
             pll.port_inclk0 = "PORT_USED",
             pll.port_locked = "PORT_USED",
             pll.port_clk0 = "PORT_USED",
             pll.port_clk1 = "PORT_USED",
             pll.width_clock = 5,
             pll.lpm_type = "altpll";

    assign sdram_clk = pll_clocks[1];

    // W9812G6KH requires DQM high during its power-up wait.
    // Release after the controller presents PRECHARGE ALL.
    always @(posedge pll_clocks[0] or negedge system_reset_n) begin
        if (!system_reset_n)
            powerup_mask <= 1'b1;
        else if (!sdram_cs_n && !sdram_ras_n && sdram_cas_n &&
                 !sdram_we_n && sdram_addr[10])
            powerup_mask <= 1'b0;
    end
    assign sdram_dqm = controller_dqm | {2{powerup_mask}};

    stage_06_report_soc soc (
        .clk_clk(pll_clocks[0]),
        .boot_led_n(boot_led_n), .key_n(key_n),
        .uart_rxd(uart_rx),
        .uart_txd(uart_tx),
        .reset_reset_n(system_reset_n),
        .sdram_addr(sdram_addr),
        .sdram_ba(sdram_ba),
        .sdram_cas_n(sdram_cas_n),
        .sdram_cke(sdram_cke),
        .sdram_cs_n(sdram_cs_n),
        .sdram_dq(sdram_dq),
        .sdram_dqm(controller_dqm),
        .sdram_ras_n(sdram_ras_n),
        .sdram_we_n(sdram_we_n)
    );
endmodule
