module connected_component #(
    parameter MAX_LABELS=16, MAX_RUNS=512, RESULT_DEPTH=8,
    parameter MAX_RESULTS=256, MAX_DIM=1024
)(
    input wire clk, input wire reset,
    input wire [3:0] avs_address, input wire avs_read, input wire avs_write,
    input wire [31:0] avs_writedata, input wire [3:0] avs_byteenable,
    output reg [31:0] avs_readdata, output wire irq,
    input wire [7:0] sink_data, input wire sink_valid, output wire sink_ready,
    input wire sink_startofpacket, input wire sink_endofpacket,
    output wire perf_done,output wire [3:0] perf_level
);
    localparam L=$clog2(MAX_LABELS), R=$clog2(MAX_RUNS), F=$clog2(RESULT_DEPTH);
    localparam C=$clog2(MAX_DIM), D=$clog2(MAX_DIM+1), AB=$clog2(MAX_DIM*MAX_DIM+1), W=16+4*C+AB;
    localparam IDLE=0, PIXELS=1, SCAN_REQ=2, SCAN_CHECK=3, FIND=4,
               ALLOC=5, ADD_RUN=6, CAN_REQ=7, CAN_ROOT=8, CAN_WRITE=9,
               RETIRE=10, DROP=11, CAN_FIND=12;
    reg [3:0] state;
    reg enabled, irq_enable, done, error, overflow;
    localparam [D-1:0] DEFAULT_DIM = MAX_DIM-2;
    reg [D-1:0] cfg_width, cfg_height, width, height;
    reg [C-1:0] x, y;
    reg [31:0] pixel_count, region_count;
    reg [15:0] next_id;
    reg [MAX_LABELS-1:0] used, seen;
    reg [L-1:0] parent [0:MAX_LABELS-1];
    reg [AB-1:0] area [0:MAX_LABELS-1];
    reg [15:0] label_id [0:MAX_LABELS-1];
    reg [C-1:0] xmin [0:MAX_LABELS-1], ymin [0:MAX_LABELS-1];
    reg [C-1:0] xmax [0:MAX_LABELS-1], ymax [0:MAX_LABELS-1];

    wire [L+2*C-1:0] run_read;
    reg bank;
    reg [R:0] prev_count, cur_count, scan_index, canon_index;
    reg [L:0] alloc_index, retire_index;
    reg in_run, row_end_pending, frame_end_pending, selected_valid;
    reg [C-1:0] run_start, pending_start, pending_end, pending_y;
    reg [L-1:0] selected, search_label;
    reg [W-1:0] results [0:RESULT_DEPTH-1];
    reg [F-1:0] read_pointer, write_pointer;
    reg [F:0] fifo_count;

    wire control_write=avs_write && avs_address==0 && avs_byteenable[0];
    wire pop=avs_write && avs_address==12 && avs_byteenable[0] &&
             avs_writedata[0] && fifo_count!=0;
    wire root_ending=(retire_index<MAX_LABELS) && used[retire_index] &&
                     parent[retire_index]==retire_index &&
                     (frame_end_pending || !seen[retire_index]);
    wire push=state==RETIRE && root_ending && fifo_count<RESULT_DEPTH &&
              region_count<MAX_RESULTS;
    wire [W-1:0] result_head=(fifo_count!=0) ? results[read_pointer] : {W{1'b0}};
    wire [W-1:0] push_data={area[retire_index],ymax[retire_index],
                          xmax[retire_index],ymin[retire_index],
                          xmin[retire_index],label_id[retire_index]};
    assign perf_done=done;
    assign perf_level=fifo_count;
    assign irq=irq_enable && (done || error || overflow || fifo_count!=0);
    assign sink_ready=!reset && enabled &&
                      (state==PIXELS || state==DROP ||
                       (state==IDLE && fifo_count==0));
    wire accept=sink_valid && sink_ready;
    wire first=(state==IDLE);
    wire [C-1:0] cx=first ? {C{1'b0}} : x;
    wire [C-1:0] cy=first ? {C{1'b0}} : y;
    wire [D-1:0] cw=first ? cfg_width : width;
    wire [D-1:0] ch=first ? cfg_height : height;
    wire last_column=(cx==cw-1'b1);
    wire last_pixel=last_column && (cy==ch-1'b1);
    wire foreground=(sink_data!=0);
    wire bad_packet=(first ? !sink_startofpacket : sink_startofpacket) ||
                    (sink_endofpacket!=last_pixel) ||
                    ((sink_data!=0) && (sink_data!=8'hff));
    wire [C:0] run_length={1'b0,pending_end}-{1'b0,pending_start}+1'b1;

    wire run_read_enable=(state==SCAN_REQ && scan_index<prev_count) ||
                         (state==CAN_REQ && canon_index<cur_count);
    wire [R:0] run_read_address=(state==SCAN_REQ) ?
        {bank,scan_index[R-1:0]} : {~bank,canon_index[R-1:0]};
    wire run_write_enable=(state==ADD_RUN && cur_count<MAX_RUNS) || state==CAN_WRITE;
    wire [R:0] run_write_address=(state==ADD_RUN) ?
        {~bank,cur_count[R-1:0]} : {~bank,canon_index[R-1:0]};
    wire [L+2*C-1:0] run_write_data=(state==ADD_RUN) ?
        {selected,pending_end,pending_start} : {search_label,run_read[2*C-1:0]};
    altsyncram #(
        .operation_mode("DUAL_PORT"), .intended_device_family("Cyclone IV E"),
        .ram_block_type("M9K"), .width_a(L+2*C), .widthad_a(R+1),
        .numwords_a(2*MAX_RUNS), .width_b(L+2*C), .widthad_b(R+1),
        .numwords_b(2*MAX_RUNS), .width_byteena_a(1),
        .address_reg_b("CLOCK0"), .outdata_reg_b("UNREGISTERED"),
        .clock_enable_input_a("BYPASS"), .clock_enable_input_b("BYPASS"),
        .read_during_write_mode_mixed_ports("OLD_DATA"),
        .power_up_uninitialized("TRUE"), .lpm_type("altsyncram")
    ) run_ram (
        .clock0(clk), .clock1(), .clocken0(1'b1), .clocken1(1'b1),
        .clocken2(1'b1), .clocken3(1'b1), .rden_a(1'b1),
        .byteena_b(1'b1), .addressstall_a(1'b0), .q_a(), .eccstatus(),
        .aclr0(1'b0), .aclr1(1'b0),
        .address_a(run_write_address), .data_a(run_write_data),
        .wren_a(run_write_enable && !reset), .byteena_a(1'b1),
        .address_b(run_read_address), .addressstall_b(!run_read_enable || reset),
        .rden_b(1'b1), .wren_b(1'b0), .data_b({(L+2*C){1'b0}}),
        .q_b(run_read)
    );

    always @(posedge clk) begin
        if (reset) begin
            fifo_count<=0; read_pointer<=0; write_pointer<=0;
        end else begin
            if (push) begin results[write_pointer]<=push_data; write_pointer<=write_pointer+1'b1; end
            if (pop) read_pointer<=read_pointer+1'b1;
            case ({push,pop})
                2'b10: fifo_count<=fifo_count+1'b1;
                2'b01: fifo_count<=fifo_count-1'b1;
                default: fifo_count<=fifo_count;
            endcase
        end
    end

    always @* begin
        avs_readdata=0;
        if (avs_read) case(avs_address)
            0: avs_readdata={29'd0,irq_enable,1'b0,enabled};
            1: avs_readdata={27'd0,(fifo_count!=0),overflow,error,done,(state!=IDLE)};
            2: avs_readdata=cfg_width;
            3: avs_readdata=cfg_height;
            4: avs_readdata=fifo_count;
            5: avs_readdata=region_count;
            6: avs_readdata={16'd0,result_head[15:0]};
            7: avs_readdata=result_head[16+C-1:16];
            8: avs_readdata=result_head[16+2*C-1:16+C];
            9: avs_readdata=result_head[16+3*C-1:16+2*C];
            10: avs_readdata=result_head[16+4*C-1:16+3*C];
            11: avs_readdata=result_head[W-1:16+4*C];
            13: avs_readdata=MAX_RESULTS;
            14: avs_readdata=MAX_LABELS;
            15: avs_readdata=pixel_count;
            default: avs_readdata=0;
        endcase
    end

    always @(posedge clk) begin
        if (reset) begin
            state<=IDLE; enabled<=0; irq_enable<=0; done<=0; error<=0; overflow<=0;
            cfg_width<=DEFAULT_DIM; cfg_height<=DEFAULT_DIM; width<=DEFAULT_DIM; height<=DEFAULT_DIM;
            x<=0; y<=0; pixel_count<=0; region_count<=0; next_id<=1;
            used<=0; seen<=0; bank<=0; prev_count<=0; cur_count<=0;
            scan_index<=0; canon_index<=0; alloc_index<=0; retire_index<=0;
            in_run<=0; run_start<=0; pending_start<=0; pending_end<=0; pending_y<=0;
            row_end_pending<=0; frame_end_pending<=0;
            selected_valid<=0; selected<=0; search_label<=0;
        end else begin
            if (control_write) begin
                enabled<=avs_writedata[0]; irq_enable<=avs_writedata[2];
                if (avs_writedata[1]) begin done<=0; error<=0; overflow<=0; end
            end
            if (avs_write && (avs_address==2 || avs_address==3)) begin
                if (avs_byteenable==15 && avs_writedata>=1 && avs_writedata<=MAX_DIM-2) begin
                    if (avs_address==2) cfg_width<=avs_writedata[D-1:0];
                    else cfg_height<=avs_writedata[D-1:0];
                end else error<=1;
            end
            if (avs_write && avs_address==12 && avs_writedata[0] && fifo_count==0)
                error<=1;

            case(state)
                IDLE, PIXELS: if (accept) begin
                    if (bad_packet) begin
                        error<=1; used<=0; in_run<=0;
                        if (sink_endofpacket) begin state<=IDLE; done<=1; end
                        else state<=DROP;
                    end else begin
                        if (first) begin
                            width<=cfg_width; height<=cfg_height;
                            used<=0; prev_count<=0; cur_count<=0; bank<=0;
                            region_count<=0; next_id<=1; done<=0;
                            pixel_count<=1; in_run<=0;
                        end else pixel_count<=pixel_count+1'b1;
                        if (last_column) begin x<=0; y<=cy+1'b1; end
                        else begin x<=cx+1'b1; y<=cy; end
                        if (foreground && (first || !in_run)) run_start<=cx;
                        if ((!first && in_run && !foreground) ||
                            (last_column && foreground)) begin
                            pending_start<=(!first && in_run) ? run_start : cx;
                            pending_end<=foreground ? cx : cx-1'b1;
                            pending_y<=cy; row_end_pending<=last_column;
                            frame_end_pending<=last_pixel; scan_index<=0;
                            selected_valid<=0; in_run<=0; state<=SCAN_REQ;
                        end else if (last_column) begin
                            in_run<=0; frame_end_pending<=last_pixel;
                            canon_index<=0; seen<=0; state<=CAN_REQ;
                        end else begin in_run<=foreground; state<=PIXELS; end
                    end
                end
                SCAN_REQ: begin
                    if (scan_index<prev_count) state<=SCAN_CHECK;
                    else if (selected_valid) state<=ADD_RUN;
                    else begin alloc_index<=0; state<=ALLOC; end
                end
                SCAN_CHECK: begin
                    if (({1'b0,run_read[2*C-1:C]}+1'b1 >= {1'b0,pending_start}) &&
                        ({1'b0,run_read[C-1:0]} <= {1'b0,pending_end}+1'b1)) begin
                        search_label<=run_read[L+2*C-1:2*C]; state<=FIND;
                    end else begin scan_index<=scan_index+1'b1; state<=SCAN_REQ; end
                end
                FIND: begin
                    if (parent[search_label]!=search_label)
                        search_label<=parent[search_label];
                    else begin
                        if (!selected_valid) begin selected<=search_label; selected_valid<=1; end
                        else if (selected!=search_label) begin
                            parent[search_label]<=selected;
                            area[selected]<=area[selected]+area[search_label];
                            if (xmin[search_label]<xmin[selected]) xmin[selected]<=xmin[search_label];
                            if (xmax[search_label]>xmax[selected]) xmax[selected]<=xmax[search_label];
                            if (ymin[search_label]<ymin[selected]) ymin[selected]<=ymin[search_label];
                            if (ymax[search_label]>ymax[selected]) ymax[selected]<=ymax[search_label];
                            if (label_id[search_label]<label_id[selected]) label_id[selected]<=label_id[search_label];
                        end
                        scan_index<=scan_index+1'b1; state<=SCAN_REQ;
                    end
                end
                ALLOC: begin
                    if (alloc_index==MAX_LABELS || next_id==0) begin
                        overflow<=1; used<=0;
                        if (frame_end_pending) begin state<=IDLE; done<=1; end
                        else state<=DROP;
                    end else if (!used[alloc_index]) begin
                        selected<=alloc_index[L-1:0]; selected_valid<=1;
                        used[alloc_index]<=1; parent[alloc_index]<=alloc_index[L-1:0];
                        area[alloc_index]<=0; label_id[alloc_index]<=next_id; next_id<=next_id+1'b1;
                        xmin[alloc_index]<=pending_start; xmax[alloc_index]<=pending_end;
                        ymin[alloc_index]<=pending_y; ymax[alloc_index]<=pending_y;
                        state<=ADD_RUN;
                    end else alloc_index<=alloc_index+1'b1;
                end
                ADD_RUN: begin
                    if (cur_count==MAX_RUNS) begin
                        overflow<=1; used<=0;
                        if (frame_end_pending) begin state<=IDLE; done<=1; end
                        else state<=DROP;
                    end else begin
                        area[selected]<=area[selected]+run_length;
                        if (pending_start<xmin[selected]) xmin[selected]<=pending_start;
                        if (pending_end>xmax[selected]) xmax[selected]<=pending_end;
                        if (pending_y>ymax[selected]) ymax[selected]<=pending_y;
                        cur_count<=cur_count+1'b1;
                        if (row_end_pending) begin canon_index<=0; seen<=0; state<=CAN_REQ; end
                        else state<=PIXELS;
                    end
                end
                CAN_REQ: begin
                    if (canon_index<cur_count) state<=CAN_ROOT;
                    else begin retire_index<=0; state<=RETIRE; end
                end
                CAN_ROOT: begin
                    // First cycle uses the registered run label; subsequent
                    // cycles walk parent links through a separate search state.
                    search_label<=run_read[L+2*C-1:2*C]; state<=CAN_FIND;
                end
                CAN_FIND: begin
                    if (parent[search_label]!=search_label) search_label<=parent[search_label];
                    else begin seen[search_label]<=1; state<=CAN_WRITE; end
                end
                CAN_WRITE: begin canon_index<=canon_index+1'b1; state<=CAN_REQ; end
                RETIRE: begin
                    if (retire_index==MAX_LABELS) begin
                        if (frame_end_pending) begin done<=1; state<=IDLE; end
                        else begin
                            bank<=~bank; prev_count<=cur_count; cur_count<=0; state<=PIXELS;
                        end
                    end else if (root_ending) begin
                        if (region_count==MAX_RESULTS) begin
                            overflow<=1; used<=0;
                            if (frame_end_pending) begin done<=1; state<=IDLE; end
                            else state<=DROP;
                        end else if (push) begin
                            used[retire_index]<=0; region_count<=region_count+1'b1;
                            retire_index<=retire_index+1'b1;
                        end
                    end else begin
                        if (used[retire_index] && parent[retire_index]!=retire_index)
                            used[retire_index]<=0;
                        retire_index<=retire_index+1'b1;
                    end
                end
                DROP: if (accept && sink_endofpacket) begin state<=IDLE; done<=1; end
                default: begin error<=1; state<=DROP; end
            endcase
        end
    end
endmodule
